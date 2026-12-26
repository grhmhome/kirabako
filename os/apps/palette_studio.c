/* Kirabako — "Palette Studio": make five-colour palettes for your cartridges.
 *
 * The whole screen is drawn with the palette being edited, so every change is a live preview. The interface picks
 * its own colours each frame from the palette's darkest and lightest slots, so it stays readable whatever you do
 * (hold SELECT to see the console's own theme for comparison).
 *
 * Controls: Left/Right slot · Up/Down red/green/blue · A more · B less (hold to speed up)
 *           L/R start from a built-in theme · C preview scene · START menu (save, load, use as system theme, export, sort, delete)
 *
 * Saved palettes live in <data dir>/palettes.txt, one per line: "Name|#rrggbb #rrggbb #rrggbb #rrggbb #rrggbb".
 * "Export" writes <data dir>/palette-<name>.json with the line to paste into a cartridge's manifest.json. */
#include "../os.h"
#include "../os_themes.h"
#include "kirabako/kirabako.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PS_MAX 100
#define PS_NAME 24

typedef struct { char name[PS_NAME]; uint32_t c[5]; } ps_entry;

typedef enum { PS_EDIT = 0, PS_MENU, PS_LOAD, PS_EXPORTED, PS_CONFIRM_DELETE } ps_mode;

static struct {
    uint32_t  c[5];          /* the palette being edited, 0xRRGGBB */
    uint32_t  base[5];       /* as it was loaded or last saved (to show unsaved changes) */
    char      name[PS_NAME];
    int       theme;         /* built-in theme last loaded with L/R */
    int       slot, chan;
    bool      let_go;        /* A or B was a menu's: it changes no colour before it is let go */
    int       hold;          /* frames A/B held: speeds up changes */
    int       scene;
    ps_mode   mode;
    int       menu, pick;
    int       current;       /* index into list of the palette last saved/loaded, -1 = none */
    ps_entry  list[PS_MAX];
    int       count;
    char     *other;         /* lines of palettes.txt this app does not use (written by hand, or past PS_MAX): kept */
    char      msg[64];
    int       msg_t;
    int       t, drop_t;     /* until then, L/R drops unsaved changes */
    kb_sound *tick, *ok, *bad;
} PS;

/* ------------------------------------------------------------------ helpers */
static int lum(uint32_t c) { return ((int)(c >> 16) * 299 + (int)((c >> 8) & 0xFF) * 587 + (int)(c & 0xFF) * 114) / 1000; }

static void apply(void) {
    kb_palette p = kb_palette_make(PS.name, PS.c[0], PS.c[1], PS.c[2], PS.c[3], PS.c[4]);
    kb_palette_set(&p);
}
static void from_theme(int t) {
    const kb_palette *p = kb_theme_get(t);
    if (!p) return;
    for (int i = 0; i < 5; i++) PS.c[i] = (uint32_t)p->colors[i].r << 16 | (uint32_t)p->colors[i].g << 8 | p->colors[i].b;
    snprintf(PS.name, sizeof PS.name, "%.23s", p->name);
    memcpy(PS.base, PS.c, sizeof PS.c);
    PS.current = -1;
    apply();
}
static void say(const char *m) { snprintf(PS.msg, sizeof PS.msg, "%s", m); PS.msg_t = 150; }

/* slots by brightness: order[0] darkest ... order[4] lightest (stable for ties) */
static void by_brightness(int order[5]) {
    for (int i = 0; i < 5; i++) order[i] = i;
    for (int i = 1; i < 5; i++)
        for (int j = i; j > 0 && lum(PS.c[order[j]]) < lum(PS.c[order[j - 1]]); j--) { int t = order[j]; order[j] = order[j - 1]; order[j - 1] = t; }
}

/* WCAG contrast ratio of two colours, ×10 (e.g. 45 = 4.5:1) */
static double lin(int v) { double s = v / 255.0; return s <= 0.04045 ? s / 12.92 : kb_pow((s + 0.055) / 1.055, 2.4); }
static double rel(uint32_t c) { return 0.2126 * lin((int)(c >> 16)) + 0.7152 * lin((int)((c >> 8) & 0xFF)) + 0.0722 * lin((int)(c & 0xFF)); }
static int contrast10(uint32_t a, uint32_t b) {
    double la = rel(a), lb = rel(b);
    if (la < lb) { double t = la; la = lb; lb = t; }
    return (int)((la + 0.05) / (lb + 0.05) * 10.0 + 0.5);
}

/* ------------------------------------------------------------------ saved palettes */
static bool list_path(char *out, size_t cap) { return os_data_file("palettes.txt", out, cap); }

static bool parse_hex6(const char **ps, uint32_t *v) {
    const char *s = *ps;
    if (*s == '#') s++;
    uint32_t r = 0;
    for (int i = 0; i < 6; i++) {
        char ch = s[i];
        int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
        if (d < 0) return false;
        r = r * 16 + (uint32_t)d;
    }
    *v = r;
    *ps = s + 6;
    return true;
}

#define PS_FILE_MAX (1024 * 1024)
static void load_list(void) {
    PS.count = 0;
    free(PS.other);
    PS.other = NULL;
    char p[600];
    size_t len;
    char *text = list_path(p, sizeof p) ? os_file_read(p, PS_FILE_MAX, &len) : NULL;
    if (!text) return;
    PS.other = calloc(1, len + 2);
    size_t no = 0;
    for (char *line = text, *next; *line; line = next) {
        size_t n = strcspn(line, "\n");
        next = line + n + (line[n] == '\n');
        line[n] = 0;
        char *bar = strchr(line, '|');
        ps_entry e;
        memset(&e, 0, sizeof e);
        bool ok = bar && bar > line && PS.count < PS_MAX;
        if (ok) {
            snprintf(e.name, sizeof e.name, "%.*s", bar - line < PS_NAME - 1 ? (int)(bar - line) : PS_NAME - 1, line);
            const char *s = bar + 1;
            for (int i = 0; i < 5 && ok; i++) {
                while (*s == ' ') s++;
                ok = parse_hex6(&s, &e.c[i]);
            }
        }
        if (ok) PS.list[PS.count++] = e;
        else if (n && PS.other) { memcpy(PS.other + no, line, n); no += n; PS.other[no++] = '\n'; }
    }
    free(text);
}

static bool save_list(void) {
    char p[600];
    if (!list_path(p, sizeof p)) return false;
    size_t cap = (size_t)PS.count * (PS_NAME + 48) + (PS.other ? strlen(PS.other) : 0) + 1, n = 0;
    char *t = malloc(cap);
    if (!t) return false;
    for (int i = 0; i < PS.count; i++) {
        const ps_entry *e = &PS.list[i];
        n += (size_t)snprintf(t + n, cap - n, "%s|#%06x #%06x #%06x #%06x #%06x\n", e->name, e->c[0], e->c[1], e->c[2], e->c[3], e->c[4]);
    }
    n += (size_t)snprintf(t + n, cap - n, "%s", PS.other ? PS.other : "");
    bool ok = os_file_write(p, t, n);   /* a failed write leaves the old list */
    free(t);
    return ok;
}

static void save_new(void) {
    char p[600];
    if (!list_path(p, sizeof p)) { say("No data folder: cannot save here"); kb_audio_play(PS.bad, KB_BUS_SFX, 1, 0, false); return; }
    if (PS.count >= PS_MAX) { say("100 palettes saved: delete one first"); kb_audio_play(PS.bad, KB_BUS_SFX, 1, 0, false); return; }
    ps_entry *e = &PS.list[PS.count];
    for (int n = 1;; n++) {   /* a free name: "My Palette 1", "My Palette 2", ... */
        snprintf(e->name, sizeof e->name, "My Palette %d", n);
        bool used = false;
        for (int i = 0; i < PS.count; i++) if (!strcmp(PS.list[i].name, e->name)) used = true;
        if (!used) break;
    }
    memcpy(e->c, PS.c, sizeof PS.c);
    PS.count++;
    if (save_list()) {
        PS.current = PS.count - 1;
        snprintf(PS.name, sizeof PS.name, "%s", e->name);
        memcpy(PS.base, PS.c, sizeof PS.c);
        apply();
        char m[64];
        snprintf(m, sizeof m, "Saved as %s", e->name);
        say(m);
        kb_audio_play(PS.ok, KB_BUS_SFX, 1, 0, false);
    } else {
        PS.count--;
        say("Saving failed");
        kb_audio_play(PS.bad, KB_BUS_SFX, 1, 0, false);
    }
}

static void save_over(void) {
    if (PS.current < 0 || PS.current >= PS.count) { save_new(); return; }
    uint32_t keep[5];
    memcpy(keep, PS.list[PS.current].c, sizeof keep);
    memcpy(PS.list[PS.current].c, PS.c, sizeof PS.c);
    if (save_list()) { memcpy(PS.base, PS.c, sizeof PS.c); say("Saved"); kb_audio_play(PS.ok, KB_BUS_SFX, 1, 0, false); }
    else { memcpy(PS.list[PS.current].c, keep, sizeof keep); say("Saving failed"); kb_audio_play(PS.bad, KB_BUS_SFX, 1, 0, false); }
}

static void export_snippet(void) {
    char file[64], p[600];
    size_t n = 0;
    for (const char *s = PS.name; *s && n + 1 < 40; s++) {
        char ch = *s;
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) file[n++] = ch;
        else if (n && file[n - 1] != '-') file[n++] = '-';
    }
    while (n && file[n - 1] == '-') n--;
    file[n] = 0;
    char fname[96];
    snprintf(fname, sizeof fname, "palette-%s.json", n ? file : "custom");
    PS.mode = PS_EXPORTED;
    if (!os_data_file(fname, p, sizeof p)) { say("No data folder: the line is on screen"); return; }
    FILE *f = fopen(p, "w");
    bool ok = f && fprintf(f, "\"palette\": [\"#%06x\", \"#%06x\", \"#%06x\", \"#%06x\", \"#%06x\"]\n", PS.c[0], PS.c[1], PS.c[2], PS.c[3], PS.c[4]) > 0;
    if (f && fclose(f) != 0) ok = false;
    char m[64];
    snprintf(m, sizeof m, ok ? "Wrote %.48s" : "Could not write %.40s", fname);
    say(m);
    kb_audio_play(ok ? PS.ok : PS.bad, KB_BUS_SFX, 1, 0, false);
}

/* ------------------------------------------------------------------ app */
static bool ps_init(void *u) {
    (void)u;
    memset(&PS, 0, sizeof PS);
    PS.theme = kb_os_palette_theme();
    if (PS.theme < 0 || PS.theme >= kb_theme_count()) PS.theme = 0;
    from_theme(PS.theme);
    if (kb_os_palette_is_custom()) {   /* start from what the menus look like now */
        const kb_palette *p = kb_os_palette();
        for (int i = 0; i < 5; i++) PS.c[i] = PS.base[i] = kb_rgb_pack(p->colors[i]);
        snprintf(PS.name, sizeof PS.name, "%.23s", p->name);
        apply();
    }
    PS.current = -1;
    load_list();
    PS.tick = kb_sound_tone(KB_WAVE_SQUARE, 1200.0f, 0.02f, 0.25f);
    PS.ok = kb_sound_sweep(KB_WAVE_TRIANGLE, 660.0f, 1320.0f, 0.15f, 0.4f);
    PS.bad = kb_sound_sweep(KB_WAVE_SQUARE, 300.0f, 150.0f, 0.15f, 0.3f);
    return true;
}

static const char *const MENU[] = { "Save as new", "Save", "Load saved", "Use as system theme", "Sort dark to light", "Export for manifest", "Delete saved", "Back" };
#define NMENU 8

static void ps_update(void *u) {
    (void)u;
    PS.t++;
    if (PS.msg_t > 0) PS.msg_t--;
    if (PS.mode != PS_EDIT) PS.let_go = true;
    if (PS.mode == PS_EXPORTED) { if (kb_btnp(KB_BTN_A) || kb_btnp(KB_BTN_B) || kb_btnp(KB_BTN_START)) PS.mode = PS_EDIT; return; }
    if (PS.mode == PS_CONFIRM_DELETE) {
        if (kb_btnp(KB_BTN_A) && PS.current >= 0 && PS.current < PS.count) {
            memmove(&PS.list[PS.current], &PS.list[PS.current + 1], sizeof(ps_entry) * (size_t)(PS.count - PS.current - 1));
            PS.count--;
            if (save_list()) say("Deleted");
            else { say("Saving failed"); load_list(); }   /* the list on the card still has it */
            PS.current = -1;
            PS.mode = PS_EDIT;
        } else if (kb_btnp(KB_BTN_B)) PS.mode = PS_MENU;
        return;
    }
    if (PS.mode == PS_LOAD) {
        if (PS.count == 0) { PS.mode = PS_MENU; return; }
        if (kb_btn_repeat(KB_BTN_UP)) PS.pick = (PS.pick + PS.count - 1) % PS.count;
        if (kb_btn_repeat(KB_BTN_DOWN)) PS.pick = (PS.pick + 1) % PS.count;
        if (kb_btnp(KB_BTN_A)) {
            memcpy(PS.c, PS.list[PS.pick].c, sizeof PS.c);
            snprintf(PS.name, sizeof PS.name, "%s", PS.list[PS.pick].name);
            memcpy(PS.base, PS.c, sizeof PS.c);
            PS.current = PS.pick;
            apply();
            PS.mode = PS_EDIT;
            kb_audio_play(PS.ok, KB_BUS_SFX, 1, 0, false);
        }
        if (kb_btnp(KB_BTN_B)) PS.mode = PS_MENU;
        return;
    }
    if (PS.mode == PS_MENU) {
        if (kb_btn_repeat(KB_BTN_UP)) { PS.menu = (PS.menu + NMENU - 1) % NMENU; kb_audio_play(PS.tick, KB_BUS_SFX, 1, 0, false); }
        if (kb_btn_repeat(KB_BTN_DOWN)) { PS.menu = (PS.menu + 1) % NMENU; kb_audio_play(PS.tick, KB_BUS_SFX, 1, 0, false); }
        if (kb_btnp(KB_BTN_B) || kb_btnp(KB_BTN_START)) PS.mode = PS_EDIT;
        if (kb_btnp(KB_BTN_A)) {
            PS.mode = PS_EDIT;
            switch (PS.menu) {
            case 0: save_new(); break;
            case 1: save_over(); break;
            case 2:
                if (PS.count) { PS.mode = PS_LOAD; PS.pick = PS.current >= 0 ? PS.current : 0; }
                else say("Nothing saved yet");
                break;
            case 3: {
                /* what is not saved yet is saved first, so it is in the theme list and can get a name there */
                if (memcmp(PS.c, PS.base, sizeof PS.c) != 0) save_new();
                kb_palette p = kb_palette_make(PS.name, PS.c[0], PS.c[1], PS.c[2], PS.c[3], PS.c[4]);
                os_use_palette(&p);
                say("System theme now. Rename: Settings");
                kb_audio_play(PS.ok, KB_BUS_SFX, 1, 0, false);
                break;
            }
            case 4: {
                int order[5];
                uint32_t c[5];
                by_brightness(order);
                for (int i = 0; i < 5; i++) c[i] = PS.c[order[i]];
                memcpy(PS.c, c, sizeof c);
                apply();
                say("Sorted: slot 0 darkest, slot 4 lightest");
                break;
            }
            case 5: export_snippet(); break;
            case 6:
                if (PS.current >= 0) PS.mode = PS_CONFIRM_DELETE;
                else say("Load a saved palette first");
                break;
            default: break;
            }
        }
        return;
    }
    /* editing */
    if (PS.let_go) { if (kb_btn(KB_BTN_A) || kb_btn(KB_BTN_B)) return; PS.let_go = false; }
    if (kb_btnp(KB_BTN_START)) { PS.mode = PS_MENU; PS.menu = 0; return; }
    if (kb_btn_repeat(KB_BTN_LEFT)) { PS.slot = (PS.slot + 4) % 5; kb_audio_play(PS.tick, KB_BUS_SFX, 1, -0.3f, false); }
    if (kb_btn_repeat(KB_BTN_RIGHT)) { PS.slot = (PS.slot + 1) % 5; kb_audio_play(PS.tick, KB_BUS_SFX, 1, 0.3f, false); }
    if (kb_btn_repeat(KB_BTN_UP)) PS.chan = (PS.chan + 2) % 3;
    if (kb_btn_repeat(KB_BTN_DOWN)) PS.chan = (PS.chan + 1) % 3;
    if (kb_btnp(KB_BTN_C)) PS.scene = (PS.scene + 1) % 3;
    int turn = (kb_btn_repeat(KB_BTN_R) ? 1 : 0) - (kb_btn_repeat(KB_BTN_L) ? 1 : 0);
    if (turn && memcmp(PS.c, PS.base, sizeof PS.c) != 0) {   /* one slip must not cost an evening's colours */
        if (!kb_btnp(KB_BTN_L) && !kb_btnp(KB_BTN_R)) turn = 0;
        else if (PS.t > PS.drop_t) { turn = 0; PS.drop_t = PS.t + 150; say("Not saved yet! Again: drop changes"); kb_audio_play(PS.bad, KB_BUS_SFX, 1, 0, false); }
    }
    if (turn) { PS.theme = (PS.theme + kb_theme_count() + turn) % kb_theme_count(); from_theme(PS.theme); PS.msg_t = 0; }
    int dir = (kb_btn(KB_BTN_A) ? 1 : 0) - (kb_btn(KB_BTN_B) ? 1 : 0);
    if (dir) {
        PS.hold++;
        /* one step on the press, then a steady repeat that speeds up the longer it is held */
        bool step = PS.hold == 1 || (PS.hold > 18 && (PS.hold % (PS.hold > 90 ? 1 : 3)) == 0);
        if (step) {
            int amount = PS.hold > 150 ? 4 : 1;
            int shift = 16 - PS.chan * 8;
            int v = (int)((PS.c[PS.slot] >> shift) & 0xFF) + dir * amount;
            v = v < 0 ? 0 : v > 255 ? 255 : v;
            PS.c[PS.slot] = (PS.c[PS.slot] & ~(0xFFu << shift)) | ((uint32_t)v << shift);
            apply();
        }
    } else PS.hold = 0;
}

/* ------------------------------------------------------------------ drawing */
static void preview(int x, int y, int w, int h, const int o[5]) {
    kb_clip(x, y, w, h);
    if (PS.scene == 0) {
        /* a little scene: sky, hills, a sun, a house, text */
        kb_rectfill(x, y, w, h, (kb_color)o[3]);
        kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
        kb_rectfill(x, y + h / 2 - 12, w, 12, (kb_color)o[4]);
        kb_fillp_reset();
        kb_circfill(x + w - 30, y + 22, 12, (kb_color)o[4]);
        for (int i = 0; i < w; i++) {
            int hy = y + h / 2 + (int)(10.0f * kb_sinf((float)i * 0.05f)) ;
            kb_vline(x + i, hy, y + h - 1, (kb_color)o[2]);
            int hy2 = y + h / 2 + 18 + (int)(8.0f * kb_sinf((float)i * 0.08f + 1.0f));
            kb_vline(x + i, hy2, y + h - 1, (kb_color)o[1]);
        }
        kb_rectfill(x + 30, y + h - 40, 34, 26, (kb_color)o[4]);
        kb_trifill(x + 26, y + h - 40, x + 47, y + h - 56, x + 68, y + h - 40, (kb_color)o[0]);
        kb_rectfill(x + 42, y + h - 28, 9, 14, (kb_color)o[1]);
        kb_rectfill(x + 0, y + h - 14, w, 14, (kb_color)o[0]);
        kb_text("Hello, five colours!", x + 6, y + h - 11, (kb_color)o[4]);
    } else if (PS.scene == 1) {
        /* shading: a dithered ball lit from the top left, every slot and every in-between mix */
        kb_rectfill(x, y, w, h, (kb_color)o[0]);
        int cx = x + w / 2, cy = y + h / 2, r = h / 2 - 6;
        for (int py = -r; py <= r; py++)
            for (int px = -r; px <= r; px++) {
                if (px * px + py * py > r * r) continue;
                float nz2 = 1.0f - (float)(px * px + py * py) / (float)(r * r);
                float nz = nz2 > 0 ? sqrtf(nz2) : 0;   /* sqrt is exact in IEEE arithmetic */
                float l = (-0.5f * (float)px / (float)r - 0.6f * (float)py / (float)r + 0.62f * nz);
                if (l < 0) l = 0;
                float lv = l * 4.0f;
                int k = (int)lv;
                float frac = lv - (float)k;
                int b = kb_bayer4(cx + px, cy + py);
                if (frac * 16.0f > (float)b + 0.5f) k++;
                if (k > 4) k = 4;
                kb_pset(cx + px, cy + py, (kb_color)o[k]);
            }
    } else {
        /* every pair of slots mixed 50/50: the in-between colours a game can make */
        int bw = w / 5, bh = h / 5;
        for (int a = 0; a < 5; a++)
            for (int b = 0; b < 5; b++) {
                kb_rectfill(x + b * bw, y + a * bh, bw, bh, (kb_color)a);
                if (a != b) {
                    kb_fillp(kb_dither_pattern(8), KB_TRANSPARENT);
                    kb_rectfill(x + b * bw, y + a * bh, bw, bh, (kb_color)b);
                    kb_fillp_reset();
                }
            }
    }
    kb_clip_reset();
}

static void ps_draw(void *u) {
    (void)u;
    /* the interface uses whichever slots are darkest / lightest right now */
    int o[5];
    by_brightness(o);
    kb_color bg = (kb_color)o[0], fg = (kb_color)o[4], dim = (kb_color)o[3], mid = (kb_color)o[2];
    int far = lum(PS.c[o[4]]) - lum(PS.c[o[0]]);   /* the lesser tones, where they can be told from the background */
    if (lum(PS.c[o[3]]) - lum(PS.c[o[0]]) < far * 2 / 5) dim = fg;
    if (lum(PS.c[o[2]]) - lum(PS.c[o[0]]) < far * 3 / 10) mid = dim;
    if (kb_btn(KB_BTN_SELECT)) kb_palette_set(kb_os_palette());
    else apply();
    kb_cls(bg);
    kb_text("PALETTE STUDIO", 4, 3, fg);
    char title[PS_NAME + 2];
    snprintf(title, sizeof title, "%s%s", PS.name, memcmp(PS.c, PS.base, sizeof PS.c) ? "*" : "");   /* * = unsaved changes */
    kb_text(title, 236 - kb_text_width(title), 3, dim);
    /* swatches */
    for (int i = 0; i < 5; i++) {
        int x = 4 + i * 47, y = 14;
        kb_rectfill(x, y, 44, 34, (kb_color)i);
        kb_color edge = lum(PS.c[i]) > lum(PS.c[o[2]]) ? bg : fg;
        if (abs(lum(PS.c[i]) - lum(PS.c[edge])) < far * 3 / 10) edge = edge == bg ? fg : bg;
        if (i == PS.slot) { kb_rect(x - 1, y - 1, 46, 36, fg); kb_rect(x, y, 44, 34, edge); kb_rect(x + 1, y + 1, 42, 32, edge); }
        char n[4];
        snprintf(n, sizeof n, "%d", i);
        kb_text(n, x + 3, y + 3, edge);
    }
    /* the selected colour: hex and channels */
    uint32_t c = PS.c[PS.slot];
    char line[64];
    snprintf(line, sizeof line, "SLOT %d  #%06X", PS.slot, c);
    kb_text(line, 4, 54, fg);
    static const char *const CH[3] = { "R", "G", "B" };
    for (int k = 0; k < 3; k++) {
        int v = (int)((c >> (16 - k * 8)) & 0xFF), y = 66 + k * 11;
        kb_text(CH[k], 4, y, k == PS.chan ? fg : mid);
        kb_rect(14, y, 130, 8, k == PS.chan ? fg : mid);
        kb_rectfill(15, y + 1, v * 128 / 255, 6, k == PS.chan ? dim : mid);
        snprintf(line, sizeof line, "%3d", v);
        kb_text(line, 148, y, k == PS.chan ? fg : mid);
        if (k == PS.chan) kb_text("<", 168, y, fg);
    }
    /* checks */
    bool ordered = true;
    int bad = -1;
    for (int i = 0; i < 4; i++) if (lum(PS.c[i]) > lum(PS.c[i + 1])) { ordered = false; bad = i; break; }
    if (ordered) kb_text("ORDER OK", 4, 101, mid);
    else { snprintf(line, sizeof line, "%d LIGHTER THAN %d", bad, bad + 1); kb_text(line, 4, 101, fg); }
    int cr = contrast10(PS.c[0], PS.c[4]);   /* text in slot 4 on slot 0; 4.5:1 is the usual minimum */
    snprintf(line, sizeof line, "CONTRAST 0/4 %d.%d:1%s", cr / 10, cr % 10, cr < 45 ? " LOW" : "");
    kb_text(line, 236 - kb_text_width(line), 101, cr < 45 ? fg : mid);
    /* preview */
    kb_rect(3, 111, 234, 106, mid);
    preview(4, 112, 232, 104, o);
    /* footer */
    if (PS.msg_t > 0) kb_text(PS.msg, 4, 222, fg);
    else kb_text("A+ B- L/R THEME C VIEW START MENU", 4, 222, dim);
    kb_text("SELECT: OS THEME", 4, 231, mid);

    if (PS.mode == PS_MENU || PS.mode == PS_LOAD || PS.mode == PS_CONFIRM_DELETE) {
        kb_rectfill(40, 40, 160, 120, bg);
        kb_rect(40, 40, 160, 120, fg);
        if (PS.mode == PS_MENU) {
            kb_text("MENU", 48, 46, fg);
            for (int i = 0; i < NMENU; i++) {
                kb_color col = i == PS.menu ? fg : mid;
                if (i == PS.menu) kb_text(">", 48, 60 + i * 12, fg);
                kb_text(MENU[i], 58, 60 + i * 12, col);
            }
        } else if (PS.mode == PS_LOAD) {
            kb_text("LOAD", 48, 46, fg);
            int first = PS.pick > 6 ? PS.pick - 6 : 0;
            for (int i = first; i < PS.count && i < first + 7; i++) {
                int y = 60 + (i - first) * 12;
                if (i == PS.pick) kb_text(">", 48, y, fg);
                for (int k = 0; k < 5; k++) {
                    /* the saved colours can only be shown by their nearest slot in the palette on screen */
                    int best = 0, bd = 1 << 30;
                    for (int s = 0; s < 5; s++) { int d = lum(PS.list[i].c[k]) - lum(PS.c[s]); d = d < 0 ? -d : d; if (d < bd) { bd = d; best = s; } }
                    kb_rectfill(58 + k * 5, y, 4, 7, (kb_color)best);
                }
                kb_text(PS.list[i].name, 86, y, i == PS.pick ? fg : mid);
            }
        } else {
            snprintf(line, sizeof line, "Delete %s?", PS.current >= 0 ? PS.list[PS.current].name : "");
            kb_text(line, 48, 70, fg);
            kb_text("A delete   B keep", 48, 90, mid);
        }
    } else if (PS.mode == PS_EXPORTED) {
        kb_rectfill(10, 60, 220, 78, bg);
        kb_rect(10, 60, 220, 78, fg);
        kb_text("PASTE INTO manifest.json:", 16, 66, fg);
        snprintf(line, sizeof line, "\"palette\": [\"#%06x\",", PS.c[0]);
        kb_text(line, 16, 80, dim);
        snprintf(line, sizeof line, "  \"#%06x\", \"#%06x\",", PS.c[1], PS.c[2]);
        kb_text(line, 16, 90, dim);
        snprintf(line, sizeof line, "  \"#%06x\", \"#%06x\"]", PS.c[3], PS.c[4]);
        kb_text(line, 16, 100, dim);
        kb_text("A: back", 16, 122, mid);
    }
}

static void ps_shutdown(void *u) {
    (void)u;
    kb_sound_free(PS.tick); kb_sound_free(PS.ok); kb_sound_free(PS.bad);
    PS.tick = PS.ok = PS.bad = NULL;
    free(PS.other);
    PS.other = NULL;
}

kb_app os_app_palette_studio(void) {
    kb_app a = { "Palette Studio", NULL, ps_init, ps_update, ps_draw, ps_shutdown };
    return a;
}

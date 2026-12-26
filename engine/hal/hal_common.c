/* Kirabako — backend-neutral HAL helpers: default key bindings and mapping files. */
#include "kirabako/kb_hal.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* Spec §5 defaults. Key names follow SDL scancode names ("Return", "Right Shift"). */
static const kb_keymap_entry g_defaults[] = {
    { KB_BTN_UP, "Up" },       { KB_BTN_DOWN, "Down" },
    { KB_BTN_LEFT, "Left" },   { KB_BTN_RIGHT, "Right" },
    { KB_BTN_A, "Z" },         { KB_BTN_B, "X" },          { KB_BTN_C, "C" },
    { KB_BTN_L, "A" },         { KB_BTN_R, "S" },
    { KB_BTN_START, "Return" },{ KB_BTN_SELECT, "Right Shift" },
};

int kb_keymap_defaults(kb_keymap_entry *out, int max) {
    int n = (int)(sizeof g_defaults / sizeof g_defaults[0]);
    if (!out) return n;
    if (n > max) n = max;
    memcpy(out, g_defaults, sizeof(kb_keymap_entry) * (size_t)n);
    return n;
}

int kb_keymap_format(const kb_keymap_entry *e, int n, char *buf, size_t cap) {
    if (!buf || cap == 0 || n < 0) return -1;
    int w = snprintf(buf, cap, "# Kirabako key mapping (Button = Key)\n");
    if (w < 0 || (size_t)w >= cap) return -1;
    for (int i = 0; i < n; i++) {
        int k = snprintf(buf + w, cap - (size_t)w, "%s = %s\n", kb_button_name((kb_button)e[i].button), e[i].key);
        if (k < 0 || (size_t)(w + k) >= cap) return -1;
        w += k;
    }
    return w;
}

bool kb_layout_compute(int out_w, int out_h, kb_scale_mode mode, int panel_w, int panel_h, kb_layout *L) {
    if (!L) return false;
    memset(L, 0, sizeof *L);
    if (out_w <= 0 || out_h <= 0) return false;
    if (panel_w < 0) panel_w = 0;
    if (panel_h <= 0) panel_h = KB_SCREEN_H;
    L->out_w = out_w; L->out_h = out_h;
    /* the picture (and panel, if any) share one scale; everything stays square */
    long lw = (long)KB_SCREEN_W + panel_w, lh = KB_SCREEN_H > panel_h ? KB_SCREEN_H : panel_h;
    double k = (double)out_w / (double)lw < (double)out_h / (double)lh ? (double)out_w / (double)lw : (double)out_h / (double)lh;
    int size;
    if (mode == KB_SCALE_INTEGER && k >= 1.0) {
        L->integer_scale = (int)k;
        size = L->integer_scale * KB_SCREEN_W;
    } else {
        size = (int)(k * KB_SCREEN_W);            /* floor: never larger than the display */
        if (size < 1) size = 1;
        if (size % KB_SCREEN_W == 0) L->integer_scale = size / KB_SCREEN_W;
    }
    L->downscaled = size < KB_SCREEN_W;
    L->size = size;
    L->scale = (float)size / (float)KB_SCREEN_W;
    int pw = panel_w ? (int)((long)panel_w * size / KB_SCREEN_W) : 0;
    int ph = panel_w ? (int)((long)panel_h * size / KB_SCREEN_H) : 0;
    L->x = (out_w - (size + pw)) / 2;
    L->y = (out_h - size) / 2;
    if (panel_w) { L->panel_x = L->x + size; L->panel_y = L->y; L->panel_w = pw; L->panel_h = ph; }
    return true;
}

const char *kb_scale_mode_name(kb_scale_mode m) {
    static const char *const n[] = { "pixel-perfect", "fill" };
    return ((int)m >= 0 && m < KB_SCALE_MODE_COUNT) ? n[m] : "?";
}

const char *kb_effect_name(kb_effect e) {
    static const char *const n[] = { "none", "scanlines", "crt" };
    return ((int)e >= 0 && e < KB_EFFECT_COUNT) ? n[e] : "?";
}

int kb_keymap_parse(const char *text, size_t len, kb_keymap_entry *out, int max, char *err, size_t errlen) {
    int n = 0, line = 1;
    size_t i = 0;
    if (!text || !out) return -1;
    while (i < len) {
        size_t s = i;
        while (i < len && text[i] != '\n') i++;
        size_t e = i;
        if (i < len) i++;
        while (s < e && isspace((unsigned char)text[s])) s++;
        while (e > s && isspace((unsigned char)text[e - 1])) e--;
        if (s == e || text[s] == '#') { line++; continue; }
        size_t eq = s;
        while (eq < e && text[eq] != '=') eq++;
        if (eq == e) { if (err) snprintf(err, errlen, "line %d: expected Button=Key", line); return -1; }
        char btn[16] = { 0 }, key[24] = { 0 };
        size_t bs = s, be = eq, ks = eq + 1, ke = e;
        while (be > bs && isspace((unsigned char)text[be - 1])) be--;
        while (ks < ke && isspace((unsigned char)text[ks])) ks++;
        if (be - bs == 0 || be - bs >= sizeof btn || ke - ks == 0 || ke - ks >= sizeof key) {
            if (err) snprintf(err, errlen, "line %d: name too long or empty", line);
            return -1;
        }
        memcpy(btn, text + bs, be - bs);
        memcpy(key, text + ks, ke - ks);
        int b = kb_button_from_name(btn);
        if (b < 0) { if (err) snprintf(err, errlen, "line %d: unknown button '%s'", line, btn); return -1; }
        if (n >= max) { if (err) snprintf(err, errlen, "too many bindings"); return -1; }
        out[n].button = b;
        snprintf(out[n].key, sizeof out[n].key, "%s", key);
        n++;
        line++;
    }
    return n;
}

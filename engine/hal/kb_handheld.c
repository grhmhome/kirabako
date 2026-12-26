/* Portable parts of the handheld backend: framebuffer conversion and gamepad mapping.
 * No Linux headers here, so this file builds and is unit-tested on every host. */
#include "kirabako/kb_handheld.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define KB_NEON 1
#endif

/* evdev constants (from linux/input-event-codes.h; repeated so macOS can build this file) */
enum { EVT_KEY = 1, EVT_ABS = 3 };
enum { ABSX = 0, ABSY = 1, ABS_HATX = 16, ABS_HATY = 17 };
enum {
    K_ESC = 1, K_BACKSPACE = 14, K_ENTER = 28, K_A = 30, K_S = 31, K_Z = 44, K_X = 45, K_C = 46, K_RSHIFT = 54,
    K_UP = 103, K_LEFT = 105, K_RIGHT = 106, K_DOWN = 108,
    B_SOUTH = 304, B_EAST = 305, B_C = 306, B_NORTH = 307, B_WEST = 308, B_Z = 309, B_TL = 310, B_TR = 311,
    B_TL2 = 312, B_TR2 = 313, B_SELECT = 314, B_START = 315, B_MODE = 316,
    B_DPAD_UP = 544, B_DPAD_DOWN = 545, B_DPAD_LEFT = 546, B_DPAD_RIGHT = 547,
};

/* ---------------------------------------------------------------- framebuffer */
static uint32_t chan(uint32_t v8, int len, int off) {
    if (len <= 0) return 0;
    if (len > 8) len = 8;
    return (v8 >> (8 - len)) << off;
}

uint32_t kb_fb_pack(const kb_fb_format *f, uint32_t argb) {
    uint32_t r = (argb >> 16) & 0xFF, g = (argb >> 8) & 0xFF, b = argb & 0xFF;
    return chan(r, f->r_len, f->r_off) | chan(g, f->g_len, f->g_off) | chan(b, f->b_len, f->b_off) | f->opaque;
}

static inline void put(uint8_t *p, int bytes, uint32_t v) {
    switch (bytes) {
    case 4: p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); break;
    case 3: p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); break;
    case 2: p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); break;
    default: break;
    }
}

void kb_fb_clear(const kb_fb_format *f, uint8_t *dst, int stride, int w, int h) {
    int bytes = f->bpp / 8;
    uint32_t black = kb_fb_pack(f, 0xFF000000u);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) put(dst + (size_t)y * (size_t)stride + (size_t)x * (size_t)bytes, bytes, black);
}

/* console pixel shown at picture position (u, v) in console units, for each orientation (clockwise) */
static inline int src_index(kb_orientation o, int u, int v) {
    switch (o) {
    case KB_ORIENT_90:  return (KB_SCREEN_H - 1 - u) * KB_SCREEN_W + v;
    case KB_ORIENT_180: return (KB_SCREEN_H - 1 - v) * KB_SCREEN_W + (KB_SCREEN_W - 1 - u);
    case KB_ORIENT_270: return u * KB_SCREEN_W + (KB_SCREEN_W - 1 - v);
    default:            return v * KB_SCREEN_W + u;
    }
}

int kb_fb_present_diff(const uint32_t *argb, uint32_t *prev, const kb_layout *L, kb_orientation o, const kb_fb_format *f,
                       uint8_t *dst, int stride) {
    if (!argb || !L || !f || !dst || L->size <= 0) return 0;
    int bytes = f->bpp / 8;
    if (bytes < 2 || bytes > 4) return 0;
    int size = L->size, x0 = L->x, y0 = L->y;
    if (size > 8192) return 0;
    /* clip the picture to the output (it always fits, but be defensive) */
    int px0 = x0 < 0 ? -x0 : 0, py0 = y0 < 0 ? -y0 : 0;
    int px1 = size, py1 = size;
    if (x0 + px1 > L->out_w) px1 = L->out_w - x0;
    if (y0 + py1 > L->out_h) py1 = L->out_h - y0;
    if (px1 <= px0 || py1 <= py0) return 0;
    /* which console column each picture column shows (kept between frames) */
    static int umap[8192], umap_size = -1;
    if (umap_size != size) {
        for (int p = 0; p < size; p++) umap[p] = (int)((long long)p * KB_SCREEN_W / size);
        umap_size = size;
    }
    /* one picture row is built in ordinary (cached) memory and copied to every framebuffer row that shows the
     * same console line: framebuffer memory is often uncached, so it is only ever written, never read back */
    static uint8_t linebuf[8192 * 4];
    uint32_t line[KB_SCREEN_W], packed[KB_SCREEN_W];
    uint32_t cache_in[8], cache_out[8];
    int ncache = 0, written = 0;
    const bool plain = bytes == 4 && f->r_off == 16 && f->r_len == 8 && f->g_off == 8 && f->g_len == 8 && f->b_off == 0 && f->b_len == 8 &&
                       (f->opaque & 0x00FFFFFFu) == 0;
    size_t span = (size_t)(px1 - px0) * (size_t)bytes;
    int py = py0;
    while (py < py1) {
        int v = (int)((long long)py * KB_SCREEN_H / size);
        int py_end = py + 1;
        while (py_end < py1 && (int)((long long)py_end * KB_SCREEN_H / size) == v) py_end++;
        /* this console line, in picture order */
        if (o == KB_ORIENT_0) memcpy(line, argb + (size_t)v * KB_SCREEN_W, sizeof line);
        else for (int u = 0; u < KB_SCREEN_W; u++) line[u] = argb[src_index(o, u, v)];
        /* unchanged since this page last showed it: nothing to write */
        if (prev) {
            uint32_t *pl = prev + (size_t)v * KB_SCREEN_W;
            if (!memcmp(pl, line, sizeof line)) { py = py_end; continue; }
            memcpy(pl, line, sizeof line);
        }
        /* the usual screens (32 bits, red-green-blue in that order) take the colours as they are; for the others the
         * five (or fewer) colours of this frame are packed once */
        if (plain) for (int u = 0; u < KB_SCREEN_W; u++) packed[u] = (line[u] & 0x00FFFFFFu) | f->opaque;
        else for (int u = 0; u < KB_SCREEN_W; u++) {
            uint32_t c = line[u];
            int k = 0;
            for (; k < ncache; k++) if (cache_in[k] == c) break;
            if (k == ncache) {
                uint32_t out = kb_fb_pack(f, c);
                if (ncache < 8) { cache_in[ncache] = c; cache_out[ncache] = out; ncache++; }
                packed[u] = out;
            } else packed[u] = cache_out[k];
        }
        if (bytes == 2) {
            uint16_t *q = (uint16_t *)(void *)linebuf;
            for (int px = px0; px < px1; px++) *q++ = (uint16_t)packed[umap[px]];
        } else if (bytes == 4 && size == 3 * KB_SCREEN_W && px0 == 0 && px1 == size) {   /* 720 x 720: every pixel three times */
            uint32_t *q = (uint32_t *)(void *)linebuf;
            int u = 0;
#ifdef KB_NEON
            for (; u + 4 <= KB_SCREEN_W; u += 4, q += 12) { uint32x4_t four = vld1q_u32(packed + u); uint32x4x3_t t = { { four, four, four } }; vst3q_u32(q, t); }
#endif
            for (; u < KB_SCREEN_W; u++, q += 3) q[0] = q[1] = q[2] = packed[u];
        } else if (bytes == 4) {
            uint32_t *q = (uint32_t *)(void *)linebuf;
            for (int px = px0; px < px1; px++) *q++ = packed[umap[px]];
        } else {
            uint8_t *q = linebuf;
            for (int px = px0; px < px1; px++, q += 3) put(q, 3, packed[umap[px]]);
        }
        for (int r = py; r < py_end; r++)
            memcpy(dst + (size_t)(y0 + r) * (size_t)stride + (size_t)(x0 + px0) * (size_t)bytes, linebuf, span);
        written += py_end - py;
        py = py_end;
    }
    return written;
}

void kb_fb_prev_reset(uint32_t *prev) {
    if (prev) for (size_t i = 0; i < (size_t)KB_SCREEN_W * KB_SCREEN_H; i++) prev[i] = 0x00123456u;
}

void kb_fb_present(const uint32_t *argb, const kb_layout *L, kb_orientation o, const kb_fb_format *f, uint8_t *dst, int stride) {
    kb_fb_present_diff(argb, NULL, L, o, f, dst, stride);
}

/* ---------------------------------------------------------------- gamepads */
static void add(kb_padmap *m, int code, int action, kb_button b) {
    for (int i = 0; i < m->ncodes; i++)
        if (m->keys[i].code == code) { m->keys[i].action = action; m->keys[i].button = b; return; }
    if (m->ncodes >= KB_PAD_MAX_CODES) return;
    m->keys[m->ncodes].code = code; m->keys[m->ncodes].action = action; m->keys[m->ncodes].button = b;
    m->ncodes++;
}
static void btn(kb_padmap *m, int code, kb_button b) { add(m, code, KB_PADACT_BUTTON, b); }
static void dpad_keys(kb_padmap *m) {
    btn(m, B_DPAD_UP, KB_BTN_UP); btn(m, B_DPAD_DOWN, KB_BTN_DOWN); btn(m, B_DPAD_LEFT, KB_BTN_LEFT); btn(m, B_DPAD_RIGHT, KB_BTN_RIGHT);
}

void kb_padmap_anbernic_h700(kb_padmap *m) {
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "anbernic-h700");
    /* by where the buttons are, not by what is printed on them: Y (left) is A, B and X (middle) are B, A (right) is C,
     * so the row under the thumb reads A B C */
    btn(m, 306, KB_BTN_A);
    btn(m, 305, KB_BTN_B); btn(m, 307, KB_BTN_B);
    btn(m, 304, KB_BTN_C);
    btn(m, 308, KB_BTN_L); btn(m, 309, KB_BTN_R);          /* L1 R1 */
    btn(m, 314, KB_BTN_L); btn(m, 315, KB_BTN_R);          /* L2 R2 */
    btn(m, 310, KB_BTN_SELECT); btn(m, 311, KB_BTN_START);
    /* MENU (312) stays free: KNULLI uses it for system hotkeys (MENU + volume = brightness) */
    dpad_keys(m);
    m->stick_x = 2; m->stick_y = 3;
}

void kb_padmap_kirabako(kb_padmap *m) {
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "kirabako");
    btn(m, 304, KB_BTN_A); btn(m, 305, KB_BTN_B); btn(m, 306, KB_BTN_C);
    btn(m, 310, KB_BTN_L); btn(m, 311, KB_BTN_R);
    btn(m, 314, KB_BTN_SELECT); btn(m, 315, KB_BTN_START);
    dpad_keys(m);
    m->stick_x = m->stick_y = -1;
}

int kb_padmap_menu_code(const kb_padmap *m) {
    int code = !strcmp(m->name, "anbernic-h700") ? 312 : !strcmp(m->name, "kirabako") ? 316 : 0;
    for (int i = 0; i < m->ncodes; i++) if (m->keys[i].code == code) return 0;
    return code;
}

kb_buttons kb_home_dpad(kb_buttons b, uint32_t *sys, kb_buttons *eaten) {
    const kb_buttons up = KB_BTN_MASK(KB_BTN_UP), down = KB_BTN_MASK(KB_BTN_DOWN), left = KB_BTN_MASK(KB_BTN_LEFT), right = KB_BTN_MASK(KB_BTN_RIGHT);
    kb_buttons pad = (kb_buttons)(b & (up | down | left | right));
    if (*sys & KB_SYS_MENU) {
        *eaten = (kb_buttons)(*eaten | pad);
        if (pad & up) *sys |= KB_SYS_SOUND_UP;
        else if (pad & down) *sys |= KB_SYS_SOUND_DOWN;
        else if (pad & right) *sys |= KB_SYS_LIGHT_UP;
        else if (pad & left) *sys |= KB_SYS_LIGHT_DOWN;
    } else *eaten = (kb_buttons)(*eaten & pad);
    return (kb_buttons)(b & ~*eaten);
}

void kb_padmap_generic(kb_padmap *m) {
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "generic-gamepad");
    btn(m, B_SOUTH, KB_BTN_A); btn(m, B_EAST, KB_BTN_B);
    btn(m, B_NORTH, KB_BTN_C); btn(m, B_WEST, KB_BTN_C);
    btn(m, B_TL, KB_BTN_L); btn(m, B_TL2, KB_BTN_L); btn(m, B_TR, KB_BTN_R); btn(m, B_TR2, KB_BTN_R);
    btn(m, B_SELECT, KB_BTN_SELECT); btn(m, B_START, KB_BTN_START);
    add(m, B_MODE, KB_PADACT_HOME, KB_BTN_START);
    dpad_keys(m);
    m->stick_x = ABSX; m->stick_y = ABSY;
}

void kb_padmap_joystick(kb_padmap *m) {
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "usb-joystick");
    btn(m, 288, KB_BTN_C); btn(m, 289, KB_BTN_A); btn(m, 290, KB_BTN_B); btn(m, 291, KB_BTN_C);
    btn(m, 292, KB_BTN_L); btn(m, 293, KB_BTN_R); btn(m, 294, KB_BTN_L); btn(m, 295, KB_BTN_R);
    btn(m, 296, KB_BTN_SELECT); btn(m, 297, KB_BTN_START);
    dpad_keys(m);
    m->stick_x = ABSX; m->stick_y = ABSY;
}

static bool bit_set(const unsigned long *b, size_t longs, int code) {
    size_t per = sizeof(unsigned long) * 8;
    if (!b || code < 0 || (size_t)code / per >= longs) return false;
    return (b[(size_t)code / per] >> ((size_t)code % per)) & 1ul;
}

int kb_input_kind(const unsigned long *keys, size_t key_longs, const unsigned long *abs, size_t abs_longs) {
    /* standard gamepad codes: BTN_SOUTH (= BTN_A) 304, BTN_DPAD_UP 544 */
    if (bit_set(keys, key_longs, 304) || bit_set(keys, key_longs, 544)) return KB_INPUT_GAMEPAD;
    /* the joystick button block BTN_TRIGGER (288) .. BTN_DEAD (303), with something to steer by */
    bool joy = false;
    for (int c = 288; c <= 303 && !joy; c++) joy = bit_set(keys, key_longs, c);
    bool steer = (bit_set(abs, abs_longs, ABSX) && bit_set(abs, abs_longs, ABSY)) ||
                 (bit_set(abs, abs_longs, ABS_HATX) && bit_set(abs, abs_longs, ABS_HATY));
    if (joy && steer) return KB_INPUT_JOYSTICK;
    if (bit_set(keys, key_longs, 44) && bit_set(keys, key_longs, 28)) return KB_INPUT_KEYBOARD;   /* KEY_Z, KEY_ENTER */
    return KB_INPUT_IGNORE;
}

void kb_padmap_keyboard(kb_padmap *m) {
    memset(m, 0, sizeof *m);
    snprintf(m->name, sizeof m->name, "keyboard");
    btn(m, K_UP, KB_BTN_UP); btn(m, K_DOWN, KB_BTN_DOWN); btn(m, K_LEFT, KB_BTN_LEFT); btn(m, K_RIGHT, KB_BTN_RIGHT);
    btn(m, K_Z, KB_BTN_A); btn(m, K_X, KB_BTN_B); btn(m, K_C, KB_BTN_C); btn(m, K_A, KB_BTN_L); btn(m, K_S, KB_BTN_R);
    btn(m, K_ENTER, KB_BTN_START); btn(m, K_RSHIFT, KB_BTN_SELECT); btn(m, K_BACKSPACE, KB_BTN_SELECT);
    add(m, K_ESC, KB_PADACT_HOME, KB_BTN_START);
    m->stick_x = m->stick_y = -1;
}

static bool icontains(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (; *hay; hay++) {
        size_t i = 0;
        while (i < n && hay[i] && tolower((unsigned char)hay[i]) == tolower((unsigned char)needle[i])) i++;
        if (i == n) return true;
    }
    return false;
}

void kb_padmap_for_device(const char *name, int kind, kb_padmap *m) {
    if (!name) name = "";
    if (icontains(name, "kirabako")) kb_padmap_kirabako(m);
    else if (icontains(name, "deeplay") || icontains(name, "anbernic") || icontains(name, "h700") || icontains(name, "rg35xx"))
        kb_padmap_anbernic_h700(m);
    else if (kind == KB_INPUT_GAMEPAD) kb_padmap_generic(m);
    else if (kind == KB_INPUT_JOYSTICK) kb_padmap_joystick(m);
    else kb_padmap_keyboard(m);
}

static int parse_target(const char *s, int *action, kb_button *b) {
    static const char *const N[KB_BTN_COUNT] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "C", "L", "R", "START", "SELECT" };
    for (int i = 0; i < KB_BTN_COUNT; i++)
        if (!strcmp(s, N[i])) { *action = KB_PADACT_BUTTON; *b = (kb_button)i; return 0; }
    if (!strcmp(s, "HOME")) { *action = KB_PADACT_HOME; *b = KB_BTN_START; return 0; }
    if (!strcmp(s, "NONE")) { *action = KB_PADACT_NONE; *b = KB_BTN_A; return 0; }
    return -1;
}

int kb_padmap_parse(kb_padmap *m, const char *text, size_t len, char *err, size_t errlen) {
    int applied = 0, line = 0;
    size_t i = 0;
    while (i < len) {
        char buf[96];
        size_t k = 0;
        line++;
        while (i < len && text[i] != '\n') { if (k < sizeof buf - 1) buf[k++] = text[i]; i++; }
        i++;
        buf[k] = '\0';
        char *h = strchr(buf, '#');
        if (h) *h = '\0';
        /* trim + upper-case */
        char *s = buf;
        while (*s && isspace((unsigned char)*s)) s++;
        char *e = s + strlen(s);
        while (e > s && isspace((unsigned char)e[-1])) *--e = '\0';
        if (!*s) continue;
        char *eq = strchr(s, '=');
        if (!eq) { if (err) snprintf(err, errlen, "line %d: expected code=BUTTON", line); return -1; }
        *eq = '\0';
        char *lhs = s, *rhs = eq + 1;
        while (*rhs && isspace((unsigned char)*rhs)) rhs++;
        for (char *c = rhs; *c; c++) *c = (char)toupper((unsigned char)*c);
        for (char *c = lhs + strlen(lhs); c > lhs && isspace((unsigned char)c[-1]);) *--c = '\0';
        for (char *c = lhs; *c; c++) *c = (char)tolower((unsigned char)*c);
        if (!strcmp(lhs, "stick")) {
            int ax, ay;
            if (!strcmp(rhs, "NONE")) { m->stick_x = m->stick_y = -1; applied++; continue; }
            if (sscanf(rhs, "%d,%d", &ax, &ay) != 2 || ax < 0 || ay < 0 || ax > 63 || ay > 63) {
                if (err) snprintf(err, errlen, "line %d: stick=X,Y expects two ABS codes", line);
                return -1;
            }
            m->stick_x = ax; m->stick_y = ay; applied++;
            continue;
        }
        char *end;
        long code = strtol(lhs, &end, 10);
        if (*lhs == '\0' || *end != '\0' || code < 0 || code > 0x2ff) {
            if (err) snprintf(err, errlen, "line %d: '%s' is not an evdev key code", line, lhs);
            return -1;
        }
        int action;
        kb_button b;
        if (parse_target(rhs, &action, &b) != 0) { if (err) snprintf(err, errlen, "line %d: unknown button '%s'", line, rhs); return -1; }
        add(m, (int)code, action, b);
        applied++;
    }
    return applied;
}

void kb_pad_event(kb_pad_state *s, const kb_padmap *m, int type, int code, int value) {
    if (type == EVT_KEY) {
        for (int i = 0; i < m->ncodes; i++) {
            if (m->keys[i].code != code) continue;
            bool down = value != 0;   /* 1 press, 2 autorepeat, 0 release */
            if (m->keys[i].action == KB_PADACT_BUTTON) {
                kb_buttons bit = KB_BTN_MASK(m->keys[i].button);
                s->keys = down ? (kb_buttons)(s->keys | bit) : (kb_buttons)(s->keys & ~bit);
            } else if (m->keys[i].action == KB_PADACT_HOME) {
                s->home = down;
            }
        }
    } else if (type == EVT_ABS) {
        if (code == ABS_HATX) s->hat_x = value < 0 ? -1 : value > 0 ? 1 : 0;
        else if (code == ABS_HATY) s->hat_y = value < 0 ? -1 : value > 0 ? 1 : 0;
        else if (code == m->stick_x || code == m->stick_y) {
            int k = code == m->stick_x ? 0 : 1;
            int lo = s->abs_min[k], hi = s->abs_max[k];
            if (lo == hi) { lo = -32768; hi = 32767; }
            long centre = ((long)lo + (long)hi) / 2, half = ((long)hi - (long)lo) / 2;
            long d = (long)value - centre;
            int dir = half > 0 && d * 2 > half ? 1 : half > 0 && -d * 2 > half ? -1 : 0;   /* 50% dead zone */
            if (k == 0) s->stick_x = dir; else s->stick_y = dir;
        }
    }
}

kb_buttons kb_pad_buttons(const kb_pad_state *s) {
    kb_buttons b = s->keys;
    int x = s->hat_x ? s->hat_x : s->stick_x, y = s->hat_y ? s->hat_y : s->stick_y;
    if (x < 0) b |= KB_BTN_MASK(KB_BTN_LEFT);
    if (x > 0) b |= KB_BTN_MASK(KB_BTN_RIGHT);
    if (y < 0) b |= KB_BTN_MASK(KB_BTN_UP);
    if (y > 0) b |= KB_BTN_MASK(KB_BTN_DOWN);
    if (s->home) b |= KB_BTN_MASK(KB_BTN_START) | KB_BTN_MASK(KB_BTN_SELECT);
    return b;
}

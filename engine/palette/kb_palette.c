/* Kirabako — palette manager, cycling, themes. */
#include "kirabako/kb_palette.h"
#include "kirabako/kb_debug.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------------ themes */
/* Each theme: five visually distinct colours ordered dark → light (tests enforce this,
 * because palette order doubles as the shading ramp for 3D lighting). */
#define T(n, a, b, c, d, e) { n, { {((a)>>16)&255,((a)>>8)&255,(a)&255}, {((b)>>16)&255,((b)>>8)&255,(b)&255}, \
    {((c)>>16)&255,((c)>>8)&255,(c)&255}, {((d)>>16)&255,((d)>>8)&255,(d)&255}, {((e)>>16)&255,((e)>>8)&255,(e)&255} } }

static const kb_palette g_themes[] = {
    T("Kawaii",      0x4A1028, 0xC8203C, 0xF0609A, 0xFFB8D4, 0xFFF6FA),
    T("Strawberry",  0x2B0F14, 0x8E1B2B, 0xE8344E, 0x7FBF4D, 0xFFE9EC),
    T("Watermelon",  0x1A2620, 0x23633C, 0xEF5F72, 0xF9AAB1, 0xF4F9E6),
    T("Blueberry",   0x141433, 0x2E3A8C, 0x4F6BD8, 0x9DB4FF, 0xEEF2FF),
    T("Raspberry",   0x33091F, 0x8A1546, 0xD6336C, 0xF59AB8, 0xFFF0F5),
    T("Peach",       0x4A2418, 0xB5543A, 0xF08A5D, 0xFFC8A2, 0xFFF4EA),
    T("Lemon",       0x2E2A0E, 0x7A6A12, 0xD9C21F, 0xFFE96B, 0xFFFDE6),
    T("Grape",       0x1F0F33, 0x4B2380, 0x8A4FD1, 0xC9A6F2, 0xF6EEFF),
    T("Cherry",      0x1A0508, 0x6E0A16, 0xC4142B, 0xF2707F, 0xFFF1EE),
    T("Kiwi",        0x2A1E12, 0x6B4F2A, 0x5FA83A, 0xB8E06A, 0xF5FFE4),
    T("Orange",      0x3A1A05, 0xA04A0C, 0xF07F16, 0xFFC266, 0xFFF6E5),
    T("Coconut",     0x2B1D16, 0x6E5340, 0xB59A80, 0xE6DCCB, 0xFFFFFA),
    T("Dragonfruit", 0x2A0A2E, 0xC2186B, 0xF0469A, 0x9BD84B, 0xFFF0FA),
    T("Plum",        0x1C0B1F, 0x4E1D52, 0x8F3B84, 0xD78FC4, 0xF9EAF4),
    T("Pineapple",   0x24301A, 0x7A5A10, 0xE0A81E, 0xFFE05A, 0xFFFBE0),
    T("Mint",        0x0F2A24, 0x1F6E5A, 0x3FBF9A, 0xA8F0D8, 0xF0FFFA),
    T("Blackberry",  0x0D0A14, 0x2A2140, 0x4E3F78, 0x8C7FBF, 0xE2DCF5),
    T("Melon",       0x2A3418, 0x5F8A2E, 0xF2A65E, 0xFFD3A8, 0xFFF8EE),
    /* ---- Mood themes (non-fruit) ---- */
    T("Sakura",      0x3B1E2B, 0x8C4A63, 0xD98BA6, 0xF6C8D6, 0xFFF5F8),
    T("Ocean",       0x0B1E3A, 0x145A8C, 0x2A9DC8, 0x8FDDF0, 0xEAFBFF),
    T("Midnight",    0x0A0A1A, 0x1E1E4A, 0x3D3A8C, 0x7C7ACC, 0xD8D6FF),
    T("Forest",      0x13241A, 0x2D4F2C, 0x4E7F3A, 0x9DBF6A, 0xE6F2C8),
    T("Sunset",      0x2B1033, 0x8A2A4F, 0xE0565B, 0xF5A25D, 0xFFE8B8),
    T("Lavender",    0x2A2240, 0x5E4F8C, 0x9A88C9, 0xCDBFEB, 0xF7F3FF),
    T("Bubblegum",   0x3A1438, 0xA3307C, 0xF26DB5, 0xFFB3DE, 0xFFF0FA),
    T("Pocket",      0x0F380F, 0x306230, 0x8BAC0F, 0xB4CC4A, 0xDCEFB0),
    T("Paper",       0x1A1A1A, 0x555555, 0x9A9A9A, 0xD0D0D0, 0xFAFAF5),
    T("Neon",        0x0D0221, 0x3B0A75, 0xE3176C, 0x2DE2E6, 0xF9F871),
    T("Arctic",      0x14263A, 0x3A6A8C, 0x7FB2CF, 0xC4E4F2, 0xFFFFFF),
    T("Ember",       0x1A0A06, 0x5C1A0B, 0xB5380F, 0xF28B21, 0xFFE08A),
    T("Galaxy",      0x090518, 0x2D1B5A, 0x6B3FA0, 0xE07AC0, 0xFFE9FF),
    T("Mocha",       0x241612, 0x5A3A2C, 0x946450, 0xC9A58A, 0xF3E6D8),
    T("Desert",      0x3A2414, 0x8A5A2E, 0xD19A5A, 0xEDC98C, 0xFFF4DC),
    T("Matcha",      0x1F2A14, 0x4A6328, 0x86A04A, 0xC3D69A, 0xF5F8E8),
    T("Twilight",    0x101230, 0x2E2A6B, 0x6A4C9C, 0xD88C9A, 0xFFD9C2),
    T("Cotton Candy",0x2E2440, 0x6E6BB0, 0xF28FB8, 0x9FE0F0, 0xFFF8FC),
};
#undef T

int kb_theme_count(void) { return (int)(sizeof g_themes / sizeof g_themes[0]); }

const char *kb_theme_family(int i) {
    if (i < 0 || i >= kb_theme_count()) return "";
    return i < KB_THEME_FRUIT_COUNT ? "Fruit" : "Mood";
}

const kb_palette *kb_theme_get(int i) {
    if (i < 0 || i >= kb_theme_count()) return NULL;
    return &g_themes[i];
}

static int ci_eq(const char *a, const char *b) {
    for (; *a && *b; a++, b++)
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
    return *a == *b;
}

int kb_theme_find(const char *name) {
    if (!name) return -1;
    for (int i = 0; i < kb_theme_count(); i++)
        if (ci_eq(g_themes[i].name, name)) return i;
    return -1;
}

/* ------------------------------------------------------------- display state */
typedef struct cycle_state {
    bool    active;
    uint8_t first, last;
    int8_t  dir;
    int     frames_per_step;
    int     counter;
} cycle_state;

static struct {
    kb_palette  pal;
    uint8_t     map[KB_PALETTE_SIZE];
    kb_color    backdrop;
    cycle_state cycles[KB_MAX_CYCLES];
    bool        cycles_paused;
    int         os_theme;
    bool        os_custom;   /* os_pal instead of a built-in theme */
    kb_palette  os_pal;
} D = { .os_theme = KB_THEME_DEFAULT };

static bool g_inited;
static void ensure_init(void) {
    if (!g_inited) { g_inited = true; kb_palette_reset_all(); }
}

void kb_palette_reset_all(void) {
    g_inited = true;
    D.pal = g_themes[KB_THEME_DEFAULT];
    kb_palette_map_reset();
    D.backdrop = 0;
    memset(D.cycles, 0, sizeof D.cycles);
    D.cycles_paused = false;
}

kb_palette kb_palette_make(const char *name, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3, uint32_t c4) {
    kb_palette p;
    memset(&p, 0, sizeof p);
    snprintf(p.name, sizeof p.name, "%s", name ? name : "Custom");
    uint32_t v[5] = { c0, c1, c2, c3, c4 };
    for (int i = 0; i < 5; i++) p.colors[i] = kb_rgb_unpack(v[i] & 0xFFFFFFu);
    return p;
}

void kb_palette_set(const kb_palette *p) {
    ensure_init();
    if (!p) { kb_violation_report(KB_VSRC_PALETTE, 0); return; }
    D.pal = *p;
    D.pal.name[KB_PALETTE_NAME_MAX - 1] = '\0';
}

const kb_palette *kb_palette_get(void) { ensure_init(); return &D.pal; }

void kb_palette_set_entry(int slot, kb_rgb rgb) {
    ensure_init();
    if (slot < 0 || slot >= KB_PALETTE_SIZE) { kb_violation_report(KB_VSRC_PALETTE, (unsigned)slot); return; }
    D.pal.colors[slot] = rgb;
}

kb_rgb kb_palette_entry(int slot) {
    ensure_init();
    if (slot < 0 || slot >= KB_PALETTE_SIZE) { kb_rgb z = { 0, 0, 0 }; return z; }
    return D.pal.colors[slot];
}

void kb_palette_map_reset(void) {
    for (int i = 0; i < KB_PALETTE_SIZE; i++) D.map[i] = (uint8_t)i;
}

bool kb_palette_set_map(const uint8_t map[KB_PALETTE_SIZE]) {
    ensure_init();
    if (!map) return false;
    for (int i = 0; i < KB_PALETTE_SIZE; i++)
        if (map[i] >= KB_PALETTE_SIZE) { kb_violation_report(KB_VSRC_PALETTE, map[i]); return false; }
    memcpy(D.map, map, KB_PALETTE_SIZE);
    return true;
}

void kb_palette_get_map(uint8_t map[KB_PALETTE_SIZE]) { ensure_init(); memcpy(map, D.map, KB_PALETTE_SIZE); }

void kb_palette_rotate(int first, int last, int dir) {
    ensure_init();
    if (first < 0 || last >= KB_PALETTE_SIZE || first >= last || dir == 0) return;
    if (dir > 0) {
        uint8_t t = D.map[last];
        for (int i = last; i > first; i--) D.map[i] = D.map[i - 1];
        D.map[first] = t;
    } else {
        uint8_t t = D.map[first];
        for (int i = first; i < last; i++) D.map[i] = D.map[i + 1];
        D.map[last] = t;
    }
}

void kb_palette_set_backdrop(kb_color slot) {
    ensure_init();
    if (!kb_color_is_opaque(slot)) { kb_violation_report(KB_VSRC_PALETTE, slot); return; }
    D.backdrop = slot;
}

kb_color kb_palette_backdrop(void) { ensure_init(); return D.backdrop; }

int kb_palette_cycle_add(int first, int last, int frames_per_step, int dir) {
    ensure_init();
    if (first < 0 || last >= KB_PALETTE_SIZE || first >= last || frames_per_step < 1 || dir == 0) return -1;
    for (int i = 0; i < KB_MAX_CYCLES; i++) {
        if (!D.cycles[i].active) {
            D.cycles[i] = (cycle_state){ true, (uint8_t)first, (uint8_t)last, (int8_t)(dir > 0 ? 1 : -1), frames_per_step, 0 };
            return i;
        }
    }
    return -1;
}

void kb_palette_cycle_remove(int h) { if (h >= 0 && h < KB_MAX_CYCLES) D.cycles[h].active = false; }
void kb_palette_cycle_clear(void) { memset(D.cycles, 0, sizeof D.cycles); }
void kb_palette_cycle_pause(bool p) { D.cycles_paused = p; }

void kb_palette_cycle_tick(void) {
    ensure_init();
    if (D.cycles_paused) return;
    for (int i = 0; i < KB_MAX_CYCLES; i++) {
        cycle_state *c = &D.cycles[i];
        if (!c->active) continue;
        if (++c->counter >= c->frames_per_step) {
            c->counter = 0;
            kb_palette_rotate(c->first, c->last, c->dir);
        }
    }
}

/* ------------------------------------------------------------------ helpers */
static uint8_t lerp8(uint8_t a, uint8_t b, float t) {
    float v = (float)a + ((float)b - (float)a) * t;
    if (v < 0.f) v = 0.f;
    if (v > 255.f) v = 255.f;
    return (uint8_t)lroundf(v);
}

void kb_palette_lerp(const kb_palette *a, const kb_palette *b, float t, kb_palette *out) {
    if (!a || !b || !out) return;
    if (t < 0.f) t = 0.f;
    if (t > 1.f) t = 1.f;
    kb_palette r;
    memset(&r, 0, sizeof r);
    snprintf(r.name, sizeof r.name, "%s", t < 0.5f ? a->name : b->name);
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        r.colors[i].r = lerp8(a->colors[i].r, b->colors[i].r, t);
        r.colors[i].g = lerp8(a->colors[i].g, b->colors[i].g, t);
        r.colors[i].b = lerp8(a->colors[i].b, b->colors[i].b, t);
    }
    *out = r;
}

float kb_rgb_luma(kb_rgb c) { return 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b; }

uint8_t kb_palette_nearest(const kb_palette *p, kb_rgb c) {
    /* "Redmean" weighted distance: cheap and perceptually reasonable. */
    int best = 0;
    long bestd = -1;
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        long rm = ((long)c.r + p->colors[i].r) / 2;
        long dr = (long)c.r - p->colors[i].r, dg = (long)c.g - p->colors[i].g, db = (long)c.b - p->colors[i].b;
        long d = (((512 + rm) * dr * dr) >> 8) + 4 * dg * dg + (((767 - rm) * db * db) >> 8);
        if (bestd < 0 || d < bestd) { bestd = d; best = i; }
    }
    return (uint8_t)best;
}

int kb_palette_unique_count(const kb_palette *p) {
    int n = 0;
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        bool dup = false;
        for (int j = 0; j < i; j++)
            if (kb_rgb_pack(p->colors[i]) == kb_rgb_pack(p->colors[j])) dup = true;
        if (!dup) n++;
    }
    return n;
}

static int hexval(int ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

int kb_palette_load_hex(const char *text, size_t len, kb_palette *out, char *err, size_t errlen) {
#define FAIL(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); return -1; } while (0)
    if (!text || !out) FAIL("null argument");
    if (len > 64 * 1024) FAIL("palette file too large");
    kb_palette p;
    memset(&p, 0, sizeof p);
    snprintf(p.name, sizeof p.name, "Imported");
    int n = 0, line = 1;
    size_t i = 0;
    while (i < len) {
        size_t s = i;
        while (i < len && text[i] != '\n') i++;
        size_t e = i;
        if (i < len) i++;
        while (s < e && isspace((unsigned char)text[s])) s++;
        while (e > s && isspace((unsigned char)text[e - 1])) e--;
        if (s == e || text[s] == ';' || (e - s >= 2 && text[s] == '/' && text[s + 1] == '/')) { line++; continue; }
        if (text[s] == '#') s++;
        if (e - s != 6) FAIL("line %d: expected RRGGBB", line);
        uint32_t v = 0;
        for (size_t k = s; k < e; k++) {
            int h = hexval((unsigned char)text[k]);
            if (h < 0) FAIL("line %d: invalid hex digit", line);
            v = (v << 4) | (uint32_t)h;
        }
        if (n >= KB_PALETTE_SIZE) FAIL("more than five colours (a Kirabako palette has exactly five)");
        p.colors[n++] = kb_rgb_unpack(v);
        line++;
    }
    if (n != KB_PALETTE_SIZE) FAIL("found %d colours, need exactly five", n);
    *out = p;
    return 0;
#undef FAIL
}

int kb_palette_save_hex(const kb_palette *p, char *buf, size_t cap) {
    if (!p || !buf || cap < 5 * 7 + 1) return -1;
    int w = 0;
    for (int i = 0; i < KB_PALETTE_SIZE; i++)
        w += snprintf(buf + w, cap - (size_t)w, "%06x\n", (unsigned)kb_rgb_pack(p->colors[i]));
    return w;
}

/* --------------------------------------------------------------- OS palette */
void kb_os_palette_set_theme(int i) {
    if (i < 0 || i >= kb_theme_count()) i = KB_THEME_DEFAULT;
    D.os_theme = i;
    D.os_custom = false;
}
void kb_os_palette_set_custom(const kb_palette *p) {
    D.os_custom = p != NULL;
    if (p) D.os_pal = *p;
}
bool kb_os_palette_is_custom(void) { return D.os_custom; }
int kb_os_palette_theme(void) { return D.os_theme; }
const kb_palette *kb_os_palette(void) { return D.os_custom ? &D.os_pal : &g_themes[D.os_theme]; }

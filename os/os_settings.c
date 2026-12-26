/* Kirabako OS — settings. */
#include "os_settings.h"
#include "os_themes.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void os_settings_defaults(os_settings *s) {
    s->theme = KB_THEME_DEFAULT;
    s->own = false;
    memset(&s->own_theme, 0, sizeof s->own_theme);
    s->show_fps = false;
    s->master = 8; s->music = 7; s->sfx = 8;
    s->mute = false;
    s->scale = KB_SCALE_INTEGER;
    s->rotation = KB_ORIENT_0;
    s->clock24 = false;
    s->brightness = 0;
    s->native = true;    /* C cartridges run out of the box, like Lua ones; developer mode can turn them off */
}

static int clampv(int v) { return v < 0 ? 0 : v > OS_VOL_STEPS ? OS_VOL_STEPS : v; }

void os_settings_apply(const os_settings *s) {
    kb_os_palette_set_theme(s->theme);
    if (s->own) kb_os_palette_set_custom(&s->own_theme);
    kb_audio_set_master((float)clampv(s->master) / OS_VOL_STEPS);
    kb_audio_set_bus_volume(KB_BUS_MUSIC, (float)clampv(s->music) / OS_VOL_STEPS);
    kb_audio_set_bus_volume(KB_BUS_SFX, (float)clampv(s->sfx) / OS_VOL_STEPS);
    kb_audio_set_mute(s->mute);
    kb_present_opts *po = kb_present_options();
    po->scale_mode = ((int)s->scale >= 0 && s->scale < KB_SCALE_MODE_COUNT) ? s->scale : KB_SCALE_INTEGER;
    po->orientation = ((int)s->rotation >= 0 && s->rotation <= KB_ORIENT_270) ? s->rotation : KB_ORIENT_0;
}

int os_settings_save(const os_settings *s, char *buf, size_t cap) {
    const kb_palette *t = kb_theme_get(s->theme);
    size_t n = 0;
    bool fits = true;
#define PUT(...) do { int k = snprintf(buf + n, cap - n, __VA_ARGS__); if (k < 0 || (size_t)k >= cap - n) fits = false; else n += (size_t)k; } while (0)
    if (!cap) return -1;
    PUT("# Kirabako settings. To change something here, switch the console off first.\n"
        "# Delete this file to go back to the standard settings and colors, for example when a theme\n"
        "# makes the menus impossible to read. Games, saves and palettes stay.\n\n"
        "# The look of the menus: a built-in theme, or the name of a palette of your own.\n"
        "theme = %s\n", t ? t->name : "Kawaii");
    if (s->own) {
        const kb_rgb *c = s->own_theme.colors;
        PUT("# Your own colors, used instead of the theme above. Remove the next line to use that theme.\n"
            "own_theme = %06x %06x %06x %06x %06x %.23s\n", (unsigned)kb_rgb_pack(c[0]), (unsigned)kb_rgb_pack(c[1]),
            (unsigned)kb_rgb_pack(c[2]), (unsigned)kb_rgb_pack(c[3]), (unsigned)kb_rgb_pack(c[4]), s->own_theme.name);
    }
    PUT("\n# Volume, 0 to 10. mute = 1: no sound.\nmaster = %d\nmusic = %d\nsfx = %d\nmute = %d\n", clampv(s->master), clampv(s->music), clampv(s->sfx), s->mute ? 1 : 0);
    PUT("\n# scale: pixel-perfect or fill. rotation: 0, 90, 180 or 270. show_fps = 1: pictures per second in games.\n"
        "scale = %s\nrotation = %d\nshow_fps = %d\n", s->scale == KB_SCALE_FIT ? "fill" : "pixel-perfect", 90 * (int)s->rotation, s->show_fps ? 1 : 0);
    if (s->brightness > 0) PUT("# 1 to 100\nbrightness = %d\n", s->brightness);
    PUT("\n# clock: 12 or 24 hours. native = 0: games written in C do not run.\nclock = %d\nnative = %d\n", s->clock24 ? 24 : 12, s->native ? 1 : 0);
#undef PUT
    return fits ? (int)n : -1;
}

/* a palette of one's own by its name (capitals do not matter) */
static bool own_by_name(const char *name, kb_palette *out) {
    static os_own_palette list[OS_OWN_MAX];
    int n = os_own_palettes(list, OS_OWN_MAX);
    for (int i = 0; i < n; i++) {
        const char *a = list[i].p.name, *b = name;
        while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
        if (!*a && !*b) { *out = list[i].p; return true; }
    }
    return false;
}

static void trim(char *s) {
    char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    memmove(s, p, strlen(p) + 1);
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
}

void os_settings_load(os_settings *s, const char *text, size_t len) {
    size_t i = len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3) ? 3 : 0;   /* some Windows editors write this first */
    while (i < len) {
        char line[128];
        size_t n = 0;
        while (i < len && text[i] != '\n') { if (n < sizeof line - 1) line[n++] = text[i]; i++; }
        i++;
        line[n] = '\0';
        char *eq = strchr(line, '=');
        if (line[0] == '#' || !eq) continue;
        *eq = '\0';
        char *k = line, *v = eq + 1;
        trim(k); trim(v);
        char *end = NULL;
        long iv = strtol(v, &end, 10);
        bool num = end && end != v && *end == '\0';
        if (!strcmp(k, "theme")) { int t = kb_theme_find(v); if (t >= 0) s->theme = t; else if (own_by_name(v, &s->own_theme)) s->own = true; }
        else if (!strcmp(k, "own_theme")) {
            unsigned c[KB_PALETTE_SIZE];
            int at = 0;
            if (sscanf(v, "%6x %6x %6x %6x %6x%n", &c[0], &c[1], &c[2], &c[3], &c[4], &at) == 5 && at > 0) {
                while (v[at] == ' ') at++;
                s->own_theme = kb_palette_make(v[at] ? v + at : "My palette", c[0], c[1], c[2], c[3], c[4]);
                os_theme_order(&s->own_theme);
                s->own = true;
            } else if (own_by_name(v, &s->own_theme)) s->own = true;
        }
        else if (!strcmp(k, "show_fps") && num) s->show_fps = iv != 0;
        else if (!strcmp(k, "master") && num) s->master = clampv((int)iv);
        else if (!strcmp(k, "music") && num) s->music = clampv((int)iv);
        else if (!strcmp(k, "sfx") && num) s->sfx = clampv((int)iv);
        else if (!strcmp(k, "mute") && num) s->mute = iv != 0;
        else if (!strcmp(k, "scale")) { if (!strcmp(v, "fill")) s->scale = KB_SCALE_FIT; else if (!strcmp(v, "pixel-perfect")) s->scale = KB_SCALE_INTEGER; }
        else if (!strcmp(k, "clock") && num) s->clock24 = iv == 24;
        else if (!strcmp(k, "brightness") && num && iv >= 1 && iv <= 100) s->brightness = (int)iv;
        else if (!strcmp(k, "native") && num) s->native = iv == 1;
        else if (!strcmp(k, "rotation") && num && (iv == 0 || iv == 90 || iv == 180 || iv == 270)) s->rotation = (kb_orientation)(iv / 90);
    }
}

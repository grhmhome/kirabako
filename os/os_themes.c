/* Kirabako OS — palettes of your own as system themes: the ones saved in Palette Studio, and palette files
 * as palette sites and paint programs write them. */
#include "os_themes.h"
#include "os.h"
#include "os_carts.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int lum(kb_rgb c) { return (c.r * 299 + c.g * 587 + c.b * 114) / 1000; }
void os_theme_order(kb_palette *p) {
    for (int i = 1; i < KB_PALETTE_SIZE; i++)
        for (int j = i; j > 0 && lum(p->colors[j]) < lum(p->colors[j - 1]); j--) { kb_rgb t = p->colors[j]; p->colors[j] = p->colors[j - 1]; p->colors[j - 1] = t; }
}

static int hexd(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

#define MANY 256
bool os_palette_read(const char *text, size_t len, kb_palette *out) {
    kb_rgb c[MANY];
    int n = 0;
    const char *end = text + len;
    if (len >= 3 && !memcmp(text, "\xEF\xBB\xBF", 3)) text += 3;   /* written by some Windows editors */
    size_t left = (size_t)(end - text);
    bool numbers = (left >= 12 && !memcmp(text, "GIMP Palette", 12)) || (left >= 8 && !memcmp(text, "JASC-PAL", 8));
    bool json = left && (text[0] == '{' || text[0] == '[');
    for (const char *s = text; s < end && n < MANY;) {
        const char *eol = memchr(s, '\n', (size_t)(end - s)), *next;
        if (!eol) eol = end;
        next = eol + (eol < end);
        while (s < eol && isspace((unsigned char)*s)) s++;
        if (s == eol || *s == ';' || (eol - s >= 2 && s[0] == '/' && s[1] == '/')) { s = next; continue; }
        if (numbers) {   /* "255 128 0  a name" */
            int v[3], k = 0;
            while (k < 3 && s < eol) {
                while (s < eol && isspace((unsigned char)*s)) s++;
                if (s == eol || !isdigit((unsigned char)*s)) break;
                int x = 0;
                while (s < eol && isdigit((unsigned char)*s)) { if (x < 1000) x = x * 10 + (*s - '0'); s++; }
                v[k++] = x > 255 ? 255 : x;
            }
            if (k == 3) c[n++] = kb_rgb_unpack((uint32_t)v[0] << 16 | (uint32_t)v[1] << 8 | (uint32_t)v[2]);
        } else while (s < eol && n < MANY) {   /* every run of six hex digits, or of eight (the first two: opacity) */
            bool marked = s > text && (s[-1] == '#' || s[-1] == 'x');
            if ((s > text && isalnum((unsigned char)s[-1]) && !marked) || hexd(*s) < 0) { s++; continue; }
            const char *e = s;
            while (e < eol && hexd(*e) >= 0) e++;
            size_t run = (size_t)(e - s);
            bool whole = e == eol || !isalnum((unsigned char)*e);
            if (whole && (run == 6 || run == 8) && (marked || !json)) {
                uint32_t v = 0;
                for (const char *q = e - 6; q < e; q++) v = v << 4 | (uint32_t)hexd(*q);
                c[n++] = kb_rgb_unpack(v);
            } else if (whole && run == 3 && s[0] && s > text && s[-1] == '#') {   /* #f80 */
                uint32_t a = (uint32_t)hexd(s[0]), b = (uint32_t)hexd(s[1]), d = (uint32_t)hexd(s[2]);
                c[n++] = kb_rgb_unpack((a * 17) << 16 | (b * 17) << 8 | d * 17);
            }
            s = e;
        }
        s = next;
    }
    if (!n) return false;
    if (n > KB_PALETTE_SIZE) {   /* choose by brightness: the darkest, the lightest and three between */
        for (int i = 1; i < n; i++)
            for (int j = i; j > 0 && lum(c[j]) < lum(c[j - 1]); j--) { kb_rgb t = c[j]; c[j] = c[j - 1]; c[j - 1] = t; }
    }
    memset(out, 0, sizeof *out);
    snprintf(out->name, sizeof out->name, "My palette");
    for (int i = 0; i < KB_PALETTE_SIZE; i++) out->colors[i] = c[(i * (n - 1) + 2) / (KB_PALETTE_SIZE - 1)];
    return true;
}

static const char *extension(const char *file) {   /* ".hex", or NULL if this is not a palette file */
    static const char *const known[] = { ".hex", ".gpl", ".pal", ".txt", ".json" };
    const char *dot = strrchr(file, '.');
    if (file[0] == '.' || !dot || dot == file) return NULL;
    for (size_t k = 0; k < sizeof known / sizeof *known; k++) {
        const char *a = dot, *b = known[k];
        while (*a && *b && tolower((unsigned char)*a) == *b) { a++; b++; }
        if (!*a && !*b) return dot;
    }
    return NULL;
}

/* what a file is called in the list: "night-train.hex" from a palette site is "Night train" */
static void file_title(const char *file, char *out, size_t cap) {
    const char *dot = strrchr(file, '.');
    size_t len = dot ? (size_t)(dot - file) : strlen(file), n = 0;
    bool spaces = memchr(file, ' ', len) != NULL, upper = false;
    for (size_t i = 0; i < len; i++) upper = upper || isupper((unsigned char)file[i]);
    for (size_t i = 0; i < len && n + 1 < cap && n < 23; i++) {
        unsigned char ch = (unsigned char)file[i];
        if (ch < 32 || ch > 126) continue;
        out[n++] = !spaces && !upper && (ch == '-' || ch == '_') ? ' ' : (char)ch;
    }
    out[n] = '\0';
    if (n && !upper && !spaces) out[0] = (char)toupper((unsigned char)out[0]);
    if (!n) snprintf(out, cap, "Palette");
}

static int by_name(const void *a, const void *b) { return strcmp(((const os_own_palette *)a)->p.name, ((const os_own_palette *)b)->p.name); }

static int scan(const char *dir, os_own_palette *out, int n, int max) {
    DIR *d = opendir(dir);
    if (!d) return n;
    int first = n;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (!extension(e->d_name)) continue;
        os_own_palette *o = &out[n];
        if (snprintf(o->path, sizeof o->path, "%s/%s", dir, e->d_name) >= (int)sizeof o->path) continue;
        size_t size;
        char *text = os_file_read(o->path, 64 * 1024, &size);
        if (!text) continue;
        if (os_palette_read(text, size, &o->p)) {
            os_theme_order(&o->p);
            file_title(e->d_name, o->p.name, sizeof o->p.name);
            o->line = -1;
            n++;
        } else kb_log(KB_LOG_WARN, "palette %s: no colours in it", e->d_name);
        free(text);
    }
    closedir(d);
    qsort(out + first, (size_t)(n - first), sizeof *out, by_name);
    return n;
}

int os_own_palettes(os_own_palette *out, int max) {
    int n = 0;
    char p[700];
    size_t len;
    char *text;
    if (os_data_file("palettes.txt", p, sizeof p) && (text = os_file_read(p, 64 * 1024, &len))) {   /* Palette Studio: "Name|#rrggbb #rrggbb ..." */
        int line = 0;
        for (char *s = text, *end = text + len; s < end && n < max; line++) {
            char *eol = memchr(s, '\n', (size_t)(end - s));
            if (!eol) eol = end;
            char *bar = memchr(s, '|', (size_t)(eol - s));
            os_own_palette *o = &out[n];
            if (bar && bar > s && os_palette_read(bar + 1, (size_t)(eol - bar - 1), &o->p)) {
                os_theme_order(&o->p);
                snprintf(o->p.name, sizeof o->p.name, "%.*s", bar - s < 23 ? (int)(bar - s) : 23, s);
                snprintf(o->path, sizeof o->path, "%.399s", p);
                o->line = line;
                n++;
            }
            s = eol + 1;
        }
        free(text);
    }
    if (os_data_file("palettes", p, sizeof p)) n = scan(p, out, n, max);
    const char *more = getenv("KIRABAKO_PALETTE_DIRS");
    if (more && *more) {
        char dirs[1024];
        snprintf(dirs, sizeof dirs, "%s", more);
        for (char *s = dirs, *next; s && *s; s = next) {
            next = strchr(s, OS_LIST_SEP);
            if (next) *next++ = '\0';
            if (*s) n = scan(s, out, n, max);
        }
    }
    return n;
}

static bool rename_line(os_own_palette *e, const char *name) {
    size_t len;
    char *text = os_file_read(e->path, 1024 * 1024 + 1, &len);   /* all of it: it is written back (as much as Palette Studio takes) */
    if (!text || len > 1024 * 1024) { free(text); return false; }
    char *s = text, *end = text + len;
    for (int k = 0; s && s < end && k < e->line; k++) { s = memchr(s, '\n', (size_t)(end - s)); if (s) s++; }
    char *bar = s && s < end ? memchr(s, '|', (size_t)(end - s)) : NULL, *eol = s && s < end ? memchr(s, '\n', (size_t)(end - s)) : NULL;
    bool ok = false;
    if (bar && (!eol || bar < eol)) {
        size_t a = (size_t)(s - text), b = strlen(name), c = (size_t)(end - bar);
        char *t = malloc(a + b + c + 1);
        if (t) {
            memcpy(t, text, a); memcpy(t + a, name, b); memcpy(t + a + b, bar, c);
            ok = os_file_write(e->path, t, a + b + c);
            free(t);
        }
    }
    free(text);
    return ok;
}

static bool rename_file(os_own_palette *e, const char *name) {
    const char *slash = strrchr(e->path, '/');
    const char *ext = slash ? extension(slash + 1) : NULL;
    if (!ext) return false;
    char to[sizeof e->path + 40];
    for (int k = 1; k < 1000; k++) {
        if (k == 1) snprintf(to, sizeof to, "%.*s/%s%s", (int)(slash - e->path), e->path, name, ext);
        else snprintf(to, sizeof to, "%.*s/%s %d%s", (int)(slash - e->path), e->path, name, k, ext);
        if (!strcmp(to, e->path)) return true;
        /* on the card "night" and "Night" are the same file: only another file is in the way */
        const char *a = to, *b = e->path;
        while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) { a++; b++; }
        if (*a || *b) { FILE *f = fopen(to, "rb"); if (f) { fclose(f); continue; } }
        if (strlen(to) >= sizeof e->path || rename(e->path, to) != 0) return false;
        snprintf(e->path, sizeof e->path, "%.399s", to);
        file_title(strrchr(e->path, '/') + 1, e->p.name, sizeof e->p.name);
        return true;
    }
    return false;
}

bool os_own_rename(os_own_palette *e, const char *name) {
    char t[24];
    size_t n = 0;
    bool file = e->path[0] && e->line < 0;
    for (const char *s = name; *s && n < sizeof t - 1; s++) {
        if (*s == '|' || (unsigned char)*s < 32) continue;
        if (file && (strchr("\\/:*?\"<>", *s) || (*s == '.' && n == 0))) continue;   /* not possible in a file's name on the card */
        t[n++] = *s;
    }
    while (n && (t[n - 1] == ' ' || (file && t[n - 1] == '.'))) n--;
    t[n] = '\0';
    if (!n) return false;
    if (file) return rename_file(e, t);
    if (e->path[0] && !rename_line(e, t)) return false;
    snprintf(e->p.name, sizeof e->p.name, "%s", t);
    return true;
}

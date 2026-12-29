/* Cartridges: manifest validation, folder / .kbx archive access, packing. See kb_cart.h and
 * docs/CARTRIDGES.md. POSIX (macOS, Linux). */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "kirabako/kb_cart.h"
#include "kirabako/kb_json.h"
#include "kirabako/kb_image.h"
#include "kirabako/kb_debug.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifndef KIRABAKO_PLATFORM
#define KIRABAKO_PLATFORM "unknown"
#endif
#ifndef KIRABAKO_ARCH
#define KIRABAKO_ARCH "unknown"
#endif

#define SETERR(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); } while (0)

const char *kb_cart_host_arch(void) { return KIRABAKO_PLATFORM "-" KIRABAKO_ARCH; }

const char *kb_cart_result_name(kb_cart_result r) {
    static const char *const n[] = { "ok", "not found", "read error", "no manifest", "bad manifest", "unsupported" };
    return (int)r >= 0 && r <= KB_CART_UNSUPPORTED ? n[r] : "?";
}

/* ------------------------------------------------------------------ paths */
bool kb_cart_path_ok(const char *rel) {
    if (!rel || !*rel) return false;
    size_t n = strlen(rel);
    if (n > KB_CART_MAX_PATH || rel[0] == '/') return false;
    const char *seg = rel;
    for (size_t i = 0; i <= n; i++) {
        char c = rel[i];
        if (c == '/' || c == '\0') {
            size_t sl = (size_t)(rel + i - seg);
            if (sl == 0) return false;                                   /* "//" or trailing '/' */
            if (sl == 1 && seg[0] == '.') return false;                  /* "." */
            if (sl == 2 && seg[0] == '.' && seg[1] == '.') return false; /* ".." */
            seg = rel + i + 1;
            continue;
        }
        bool okc = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!okc) return false;
    }
    return true;
}

/* "a/b" into dst; false (dst emptied) if it would not fit. */
static bool join(char *dst, size_t cap, const char *a, const char *b) {
    size_t la = strlen(a), lb = strlen(b);
    if (la + 1 + lb + 1 > cap) { if (cap) dst[0] = '\0'; return false; }
    memcpy(dst, a, la);
    dst[la] = '/';
    memcpy(dst + la + 1, b, lb + 1);
    return true;
}

/* ------------------------------------------------------------------ manifest */
static bool copy_field(const kb_json *root, const char *key, char *dst, size_t cap, bool required, char *err, size_t errlen) {
    const kb_json *v = kb_json_get(root, key);
    if (!v) {
        if (required) { SETERR("manifest: \"%s\" is missing", key); return false; }
        dst[0] = '\0';
        return true;
    }
    if (v->type != KB_JSON_STRING) { SETERR("manifest: \"%s\" must be text", key); return false; }
    if (v->length >= cap) { SETERR("manifest: \"%s\" is too long (max %u)", key, (unsigned)(cap - 1)); return false; }
    if (required && v->length == 0) { SETERR("manifest: \"%s\" is empty", key); return false; }
    for (size_t i = 0; i < v->length; i++)
        if ((unsigned char)v->string[i] < 0x20 && v->string[i] != '\n') { SETERR("manifest: \"%s\" has control characters", key); return false; }
    memcpy(dst, v->string, v->length + 1);
    return true;
}

static bool parse_version(const char *s, int v[3]) {
    v[0] = v[1] = v[2] = 0;
    int k = 0;
    if (!*s) return false;
    while (*s && k < 3) {
        if (*s < '0' || *s > '9') return false;
        long x = 0;
        while (*s >= '0' && *s <= '9') { x = x * 10 + (*s - '0'); if (x > 9999) return false; s++; }
        v[k++] = (int)x;
        if (*s == '.') s++;
        else if (*s) return false;
    }
    return *s == '\0';
}

static bool parse_hex(const char *s, uint32_t *out) {
    if (*s == '#') s++;
    if (strlen(s) != 6) return false;
    uint32_t v = 0;
    for (int i = 0; i < 6; i++) {
        char c = s[i];
        int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return false;
        v = v * 16 + (uint32_t)d;
    }
    *out = v;
    return true;
}

static char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c; }

/* how many letters to add, drop or change to make b of a (capitals do not count); long texts only as far as they are kept */
static int typos(const char *a, const char *b) {
    int row[32], nb = (int)strlen(b);
    if (nb > 31) nb = 31;
    for (int j = 0; j <= nb; j++) row[j] = j;
    for (int i = 0; a[i] && i < 63; i++) {
        int diag = row[0];
        row[0] = i + 1;
        for (int j = 0; j < nb; j++) {
            int best = diag + (lower(a[i]) != lower(b[j]));
            diag = row[j + 1];
            if (diag + 1 < best) best = diag + 1;
            if (row[j] + 1 < best) best = row[j] + 1;
            row[j + 1] = best;
        }
    }
    return row[nb];
}

/* the theme whose name is meant, probably; NULL when none is close */
static const char *near_theme(const char *name) {
    const char *best = NULL;
    int least = 0;
    for (int t = 0; t < kb_theme_count(); t++) {
        const char *n = kb_theme_get(t)->name;
        int d = typos(name, n);
        if (d <= 1 + (int)strlen(n) / 3 && (!best || d < least)) { best = n; least = d; }
    }
    return best;
}

kb_cart_result kb_cart_manifest_parse(const char *json, size_t len, kb_cart_manifest *m, char *err, size_t errlen) {
    memset(m, 0, sizeof *m);
    if (len > KB_CART_MAX_MANIFEST) { SETERR("manifest.json is larger than 64 KB"); return KB_CART_BAD_MANIFEST; }
    kb_json_doc doc;
    if (!kb_json_parse(json, len, &doc)) {
        SETERR("manifest.json line %d: %s", doc.error_line, doc.error);
        kb_json_free(&doc);
        return KB_CART_BAD_MANIFEST;
    }
    kb_cart_result r = KB_CART_BAD_MANIFEST;
    const kb_json *root = doc.root, *v;
    char runtime[16], type[12];
    if (root->type != KB_JSON_OBJECT) { SETERR("manifest.json must be an object"); goto out; }
    v = kb_json_get(root, "kirabako");
    if (!v || v->type != KB_JSON_NUMBER || !(v->number >= 1 && v->number <= 1e9) || v->number != (double)(int)v->number) { SETERR("manifest: \"kirabako\" must be the format number (1)"); goto out; }
    m->format = (int)v->number;
    if (!copy_field(root, "id", m->id, sizeof m->id, true, err, errlen) ||
        !copy_field(root, "name", m->name, sizeof m->name, true, err, errlen) ||
        !copy_field(root, "developer", m->developer, sizeof m->developer, true, err, errlen) ||
        !copy_field(root, "version", m->version, sizeof m->version, true, err, errlen) ||
        !copy_field(root, "description", m->description, sizeof m->description, false, err, errlen) ||
        !copy_field(root, "type", type, sizeof type, true, err, errlen) ||
        !copy_field(root, "runtime", runtime, sizeof runtime, true, err, errlen) ||
        !copy_field(root, "engine", m->engine, sizeof m->engine, true, err, errlen) ||
        !copy_field(root, "icon", m->icon, sizeof m->icon, false, err, errlen)) goto out;
    for (const char *c = m->id; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '-' || *c == '_')) { SETERR("manifest: \"id\" may only use a-z 0-9 . - _"); goto out; }
    if (strcmp(type, "game") && strcmp(type, "app") && strcmp(type, "demo")) { SETERR("manifest: \"type\" must be game, app or demo"); goto out; }
    snprintf(m->type, sizeof m->type, "%s", type);
    int ev[3];
    if (!parse_version(m->engine, ev)) { SETERR("manifest: \"engine\" must look like 0.1.0"); goto out; }
    if (m->icon[0] && !kb_cart_path_ok(m->icon)) { SETERR("manifest: bad \"icon\" path"); goto out; }
    /* palette: a theme name or five "#RRGGBB" colours */
    v = kb_json_get(root, "palette");
    if (v) {
        if (v->type == KB_JSON_STRING) {
            int t = kb_theme_find(v->string);
            if (t < 0) {
                const char *near = near_theme(v->string);
                if (near) SETERR("manifest: unknown palette \"%.24s\"; did you mean \"%s\"?", v->string, near);
                else SETERR("manifest: unknown palette \"%.24s\" (a theme's name or five colours)", v->string);
                goto out;
            }
            m->palette = *kb_theme_get(t);
            m->has_palette = true;
        } else if (v->type == KB_JSON_ARRAY && v->length == KB_PALETTE_SIZE) {
            uint32_t c[KB_PALETTE_SIZE];
            for (int i = 0; i < KB_PALETTE_SIZE; i++) {
                const kb_json *e = kb_json_at(v, (size_t)i);
                if (!e || e->type != KB_JSON_STRING || !parse_hex(e->string, &c[i])) { SETERR("manifest: palette colours must be \"#RRGGBB\""); goto out; }
            }
            m->palette = kb_palette_make(m->name, c[0], c[1], c[2], c[3], c[4]);
            m->has_palette = true;
        } else { SETERR("manifest: \"palette\" must be a theme name or five colours"); goto out; }
    }
    v = kb_json_get(root, "controls");
    if (v) {
        if (v->type != KB_JSON_ARRAY) { SETERR("manifest: \"controls\" must be a list of buttons"); goto out; }
        for (const kb_json *e = v->child; e; e = e->next) {
            int b = e->type == KB_JSON_STRING ? kb_button_from_name(e->string) : -1;
            if (e->type != KB_JSON_STRING) { SETERR("manifest: \"controls\" must be a list of button names"); goto out; }
            if (b < 0) { SETERR("manifest: \"controls\": no button \"%.12s\" (A B C L R UP DOWN LEFT RIGHT START SELECT)", e->string); goto out; }
            m->controls |= KB_BTN_MASK(b);
        }
    }
    v = kb_json_get(root, "audio");
    if (v && v->type != KB_JSON_BOOL) { SETERR("manifest: \"audio\" must be true or false"); goto out; }
    m->audio = kb_json_bool(v, false);

    if (!strcmp(runtime, "lua")) {
        m->runtime = KB_CART_RT_LUA;
        if (!copy_field(root, "entry", m->entry, sizeof m->entry, true, err, errlen)) goto out;
        if (!kb_cart_path_ok(m->entry)) { SETERR("manifest: bad \"entry\" path"); goto out; }
        snprintf(m->architectures, sizeof m->architectures, "any");
    } else if (!strcmp(runtime, "native")) {
        m->runtime = KB_CART_RT_NATIVE;
        v = kb_json_get(root, "native");
        if (!v || v->type != KB_JSON_OBJECT || v->length == 0) { SETERR("manifest: native software needs a \"native\" table of targets"); goto out; }
        const char *host = kb_cart_host_arch();
        bool found = false;
        size_t al = 0;
        for (const kb_json *e = v->child; e; e = e->next) {
            if (e->type != KB_JSON_STRING || !kb_cart_path_ok(e->string)) { SETERR("manifest: bad path for native target \"%s\"", e->key); goto out; }
            int w = snprintf(m->architectures + al, sizeof m->architectures - al, "%s%s", al ? " " : "", e->key);
            if (w > 0 && (size_t)w < sizeof m->architectures - al) al += (size_t)w;
            if (!strcmp(e->key, host)) { snprintf(m->entry, sizeof m->entry, "%s", e->string); found = true; }
        }
        r = KB_CART_OK;
        if (!found) { SETERR("built for %s, not for this console (%s)", m->architectures, host); r = KB_CART_UNSUPPORTED; }
    } else {
        SETERR("runtime \"%s\" is not supported by this console", runtime);
        r = KB_CART_UNSUPPORTED;
        goto out;
    }
    if (m->format > KB_CART_FORMAT) { SETERR("made for a newer cartridge format (%d)", m->format); r = KB_CART_UNSUPPORTED; goto out; }
    int have[3];
    parse_version(KB_VERSION_STRING, have);
    if (ev[0] > have[0] || (ev[0] == have[0] && (ev[1] > have[1] || (ev[1] == have[1] && ev[2] > have[2])))) {
        SETERR("needs engine %s; this console has %s", m->engine, KB_VERSION_STRING);
        r = KB_CART_UNSUPPORTED;
        goto out;
    }
    if (r != KB_CART_UNSUPPORTED) r = KB_CART_OK;
out:
    kb_json_free(&doc);
    return r;
}

/* ------------------------------------------------------------------ CRC-32 */
static uint32_t crc32_buf(uint32_t c, const uint8_t *p, size_t n) {
    static uint32_t t[256];
    if (!t[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t x = i; for (int k = 0; k < 8; k++) x = (x & 1) ? 0xEDB88320u ^ (x >> 1) : x >> 1; t[i] = x; }
    c ^= 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) c = t[(c ^ p[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

/* ------------------------------------------------------------------ cartridge object */
typedef struct kbx_entry { char path[KB_CART_MAX_PATH + 1]; uint32_t off, size, crc; } kbx_entry;

struct kb_cart {
    char location[PATH_MAX];
    char root_real[PATH_MAX];     /* folder carts */
    bool archive;
    FILE *f;                      /* archive carts */
    uint64_t file_size;
    kbx_entry *entries;
    int nentries;
    kb_cart_manifest info;
    kb_cart_result status;
    struct stat st;               /* of the archive file, or of manifest.json */
};

static bool is_kbx_name(const char *p) {
    size_t n = strlen(p);
    return n > 4 && (!strcmp(p + n - 4, ".kbx") || !strcmp(p + n - 4, ".KBX"));
}

bool kb_cart_candidate(const char *path) {
    struct stat st;
    if (!path || stat(path, &st) != 0) return false;
    if (S_ISREG(st.st_mode)) return is_kbx_name(path);
    if (S_ISDIR(st.st_mode)) {
        char m[PATH_MAX];
        return join(m, sizeof m, path, "manifest.json") && stat(m, &st) == 0 && S_ISREG(st.st_mode);
    }
    return false;
}

static uint32_t rd32le(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

static kb_cart_result open_archive(kb_cart *c, char *err, size_t errlen) {
    c->f = fopen(c->location, "rb");
    if (!c->f) { SETERR("cannot open: %s", strerror(errno)); return KB_CART_READ_ERROR; }
    if (fstat(fileno(c->f), &c->st) != 0 || !S_ISREG(c->st.st_mode)) { SETERR("not a regular file"); return KB_CART_READ_ERROR; }
    c->file_size = (uint64_t)c->st.st_size;
    if (c->file_size > KB_CART_MAX_ARCHIVE) { SETERR("archive larger than 256 MB"); return KB_CART_READ_ERROR; }
    uint8_t h[12];
    if (fread(h, 1, 12, c->f) != 12 || memcmp(h, "KBX1", 4)) { SETERR("not a Kirabako archive"); return KB_CART_NO_MANIFEST; }
    uint32_t n = rd32le(h + 4), dirsize = rd32le(h + 8);
    if (n == 0 || n > KB_CART_MAX_ENTRIES || dirsize > n * (2u + KB_CART_MAX_PATH + 12u) || 12u + (uint64_t)dirsize > c->file_size) {
        SETERR("damaged archive directory"); return KB_CART_READ_ERROR;
    }
    uint8_t *dir = malloc(dirsize ? dirsize : 1);
    c->entries = calloc(n, sizeof(kbx_entry));
    if (!dir || !c->entries) { free(dir); SETERR("out of memory"); return KB_CART_READ_ERROR; }
    if (fread(dir, 1, dirsize, c->f) != dirsize) { free(dir); SETERR("damaged archive directory"); return KB_CART_READ_ERROR; }
    size_t p = 0;
    for (uint32_t i = 0; i < n; i++) {
        if (p + 2 > dirsize) { free(dir); SETERR("damaged archive directory"); return KB_CART_READ_ERROR; }
        unsigned pl = (unsigned)dir[p] | ((unsigned)dir[p + 1] << 8);
        p += 2;
        if (pl == 0 || pl > KB_CART_MAX_PATH || p + pl + 12 > dirsize) { free(dir); SETERR("damaged archive directory"); return KB_CART_READ_ERROR; }
        kbx_entry *e = &c->entries[i];
        memcpy(e->path, dir + p, pl);
        e->path[pl] = '\0';
        p += pl;
        e->off = rd32le(dir + p); e->size = rd32le(dir + p + 4); e->crc = rd32le(dir + p + 8);
        p += 12;
        if (strlen(e->path) != pl || !kb_cart_path_ok(e->path)) { free(dir); SETERR("archive holds an unsafe path"); return KB_CART_READ_ERROR; }
        if ((uint64_t)e->off < 12u + dirsize || (uint64_t)e->off + e->size > c->file_size || e->size > KB_CART_MAX_FILE) {
            free(dir); SETERR("archive entry out of bounds"); return KB_CART_READ_ERROR;
        }
        for (uint32_t k = 0; k < i; k++)
            if (!strcmp(c->entries[k].path, e->path)) { free(dir); SETERR("archive lists a file twice"); return KB_CART_READ_ERROR; }
        c->nentries = (int)i + 1;
    }
    free(dir);
    if (p != dirsize) { SETERR("damaged archive directory"); return KB_CART_READ_ERROR; }
    return KB_CART_OK;
}

static const kbx_entry *find_entry(const kb_cart *c, const char *rel) {
    for (int i = 0; i < c->nentries; i++) if (!strcmp(c->entries[i].path, rel)) return &c->entries[i];
    return NULL;
}

static bool read_any(kb_cart *c, const char *rel, uint8_t **data, size_t *len, size_t maxlen, char *err, size_t errlen) {
    *data = NULL;
    if (len) *len = 0;
    if (!kb_cart_path_ok(rel)) { SETERR("bad file name \"%s\"", rel ? rel : ""); return false; }
    if (c->archive) {
        const kbx_entry *e = find_entry(c, rel);
        if (!e) { SETERR("%s: not in the cartridge", rel); return false; }
        if (e->size > maxlen) { SETERR("%s: too large", rel); return false; }
        uint8_t *b = malloc((size_t)e->size + 1);
        if (!b) { SETERR("out of memory"); return false; }
        if (fseek(c->f, (long)e->off, SEEK_SET) != 0 || fread(b, 1, e->size, c->f) != e->size) { free(b); SETERR("%s: read error", rel); return false; }
        if (crc32_buf(0, b, e->size) != e->crc) { free(b); SETERR("%s: damaged (checksum)", rel); return false; }
        b[e->size] = 0;
        *data = b;
        if (len) *len = e->size;
        return true;
    }
    char full[PATH_MAX], real[PATH_MAX];
    if (!join(full, sizeof full, c->root_real, rel)) { SETERR("path too long"); return false; }
    if (!realpath(full, real)) { SETERR("%s: not in the cartridge", rel); return false; }
    size_t rl = strlen(c->root_real);
    if (strncmp(real, c->root_real, rl) != 0 || real[rl] != '/') { SETERR("%s: points outside the cartridge", rel); return false; }
#ifdef _WIN32
    /* Windows finds Hero.png for hero.png; the consoles (Linux) do not, so it is caught here */
    if (strcmp(real + rl + 1, rel) != 0) { SETERR("%s: the file is called %.120s; capital letters must match", rel, real + rl + 1); return false; }
#endif
    FILE *f = fopen(real, "rb");
    if (!f) { SETERR("%s: %s", rel, strerror(errno)); return false; }
    struct stat st;
    if (fstat(fileno(f), &st) != 0 || !S_ISREG(st.st_mode)) { fclose(f); SETERR("%s: not a file", rel); return false; }
    if ((uint64_t)st.st_size > maxlen) { fclose(f); SETERR("%s: too large", rel); return false; }
    size_t n = (size_t)st.st_size;
    uint8_t *b = malloc(n + 1);
    if (!b) { fclose(f); SETERR("out of memory"); return false; }
    if (fread(b, 1, n, f) != n) { free(b); fclose(f); SETERR("%s: read error", rel); return false; }
    fclose(f);
    b[n] = 0;
    *data = b;
    if (len) *len = n;
    return true;
}

bool kb_cart_read(kb_cart *c, const char *rel, uint8_t **data, size_t *len, char *err, size_t errlen) {
    if (!c || !data) return false;
    return read_any(c, rel, data, len, KB_CART_MAX_FILE, err, errlen);
}

bool kb_cart_exists(kb_cart *c, const char *rel) {
    if (!c || !kb_cart_path_ok(rel)) return false;
    if (c->archive) return find_entry(c, rel) != NULL;
    char full[PATH_MAX], real[PATH_MAX];
    if (!join(full, sizeof full, c->root_real, rel) || !realpath(full, real)) return false;
    size_t rl = strlen(c->root_real);
    struct stat st;
    return !strncmp(real, c->root_real, rl) && real[rl] == '/' && stat(real, &st) == 0 && S_ISREG(st.st_mode);
}

kb_cart *kb_cart_open(const char *path, kb_cart_result *result, char *err, size_t errlen) {
    kb_cart_result dummy;
    if (!result) result = &dummy;
    if (err && errlen) err[0] = '\0';
    struct stat st;
    if (!path || stat(path, &st) != 0) { *result = KB_CART_NOT_FOUND; SETERR("nothing at %s", path ? path : "(null)"); return NULL; }
    kb_cart *c = calloc(1, sizeof *c);
    if (!c) { *result = KB_CART_READ_ERROR; SETERR("out of memory"); return NULL; }
    snprintf(c->location, sizeof c->location, "%s", path);
    kb_cart_result r;
    if (S_ISREG(st.st_mode)) {
        c->archive = true;
        if (!is_kbx_name(path)) { r = KB_CART_NO_MANIFEST; SETERR("not a .kbx cartridge"); goto fail; }
        r = open_archive(c, err, errlen);
        if (r != KB_CART_OK) goto fail;
        if (!find_entry(c, "manifest.json")) { r = KB_CART_NO_MANIFEST; SETERR("no manifest.json in the archive"); goto fail; }
    } else if (S_ISDIR(st.st_mode)) {
        if (!realpath(path, c->root_real)) { r = KB_CART_READ_ERROR; SETERR("cannot read the folder"); goto fail; }
        char m[PATH_MAX];
        if (!join(m, sizeof m, c->root_real, "manifest.json") || lstat(m, &c->st) != 0) { r = KB_CART_NO_MANIFEST; SETERR("no manifest.json"); goto fail; }
        if (!S_ISREG(c->st.st_mode)) { r = KB_CART_BAD_MANIFEST; SETERR("manifest.json is not a plain file"); goto fail; }
    } else { r = KB_CART_READ_ERROR; SETERR("not a folder or file"); goto fail; }
    {
        uint8_t *text = NULL;
        size_t len = 0;
        if (!read_any(c, "manifest.json", &text, &len, KB_CART_MAX_MANIFEST, err, errlen)) {
            r = c->archive || len == 0 ? KB_CART_READ_ERROR : KB_CART_BAD_MANIFEST;
            /* an oversized manifest is a bad manifest, not a read error */
            if (err && strstr(err, "too large")) r = KB_CART_BAD_MANIFEST;
            goto fail;
        }
        r = kb_cart_manifest_parse((const char *)text, len, &c->info, err, errlen);
        free(text);
        if (r != KB_CART_OK && r != KB_CART_UNSUPPORTED) goto fail;
        if (r == KB_CART_OK && !kb_cart_exists(c, c->info.entry)) {
            SETERR("entry \"%s\" is missing", c->info.entry);
            r = KB_CART_BAD_MANIFEST;
            goto fail;
        }
    }
    c->status = r;
    *result = r;
    return c;
fail:
    *result = r;
    kb_cart_close(c);
    return NULL;
}

void kb_cart_close(kb_cart *c) {
    if (!c) return;
    if (c->f) fclose(c->f);
    free(c->entries);
    free(c);
}

const kb_cart_manifest *kb_cart_info(const kb_cart *c) { return c ? &c->info : NULL; }
kb_cart_result kb_cart_status(const kb_cart *c) { return c ? c->status : KB_CART_NOT_FOUND; }
const char *kb_cart_location(const kb_cart *c) { return c ? c->location : ""; }
bool kb_cart_is_archive(const kb_cart *c) { return c && c->archive; }
const char *kb_cart_entry(const kb_cart *c, int i) { return c && c->archive && i >= 0 && i < c->nentries ? c->entries[i].path : NULL; }

bool kb_cart_present(const kb_cart *c) {
    if (!c) return false;
    struct stat st;
    /* an archive is open, so its file keeps its number. A folder's manifest is not, and FAT and exFAT make numbers up:
     * the same file gets another one when the kernel has needed the memory. Its size and time tell as much. */
    if (c->archive) return stat(c->location, &st) == 0 && st.st_ino == c->st.st_ino && st.st_size == c->st.st_size && st.st_mtime == c->st.st_mtime;
    char m[PATH_MAX];
    return join(m, sizeof m, c->root_real, "manifest.json") && stat(m, &st) == 0 && st.st_size == c->st.st_size && st.st_mtime == c->st.st_mtime;
}

bool kb_cart_icon16(kb_cart *c, char rows[16][17]) {
    if (!c || !c->info.icon[0]) return false;
    uint8_t *data = NULL;
    size_t len = 0;
    if (!read_any(c, c->info.icon, &data, &len, 1024 * 1024, NULL, 0)) return false;
    kb_surface *s = kb_image_from_png(data, len, NULL, 0);
    free(data);
    if (!s) return false;
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            uint8_t v = s->pixels[(y * s->h / 16) * s->pitch + x * s->w / 16];
            rows[y][x] = v == KB_TRANSPARENT ? '.' : (char)('0' + v);
        }
        rows[y][16] = '\0';
    }
    kb_surface_destroy(s);
    return true;
}

/* ------------------------------------------------------------------ packing */
typedef struct pack_list { char (*paths)[KB_CART_MAX_PATH + 1]; int n, cap; } pack_list;

static int cmp_path(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }

static bool walk(const char *root, const char *rel, pack_list *L, int depth, char *err, size_t errlen) {
    if (depth > 16) { SETERR("folders nested too deeply"); return false; }
    char dir[PATH_MAX];
    if (rel[0] ? !join(dir, sizeof dir, root, rel) : strlen(root) >= sizeof dir) { SETERR("path too long"); return false; }
    if (!rel[0]) memcpy(dir, root, strlen(root) + 1);
    DIR *d = opendir(dir);
    if (!d) { SETERR("cannot read %s", dir); return false; }
    struct dirent *e;
    bool ok = true;
    while (ok && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;   /* ., .., and hidden files (.DS_Store, .git) are left out */
        char r2[PATH_MAX];
        if (rel[0] ? !join(r2, sizeof r2, rel, e->d_name) : strlen(e->d_name) >= sizeof r2) { SETERR("path too long"); ok = false; break; }
        if (!rel[0]) memcpy(r2, e->d_name, strlen(e->d_name) + 1);
        if (!kb_cart_path_ok(r2)) { SETERR("\"%s\": names may only use letters, digits, . _ - (max %d characters)", r2, KB_CART_MAX_PATH); ok = false; break; }
        char full[PATH_MAX];
        if (!join(full, sizeof full, root, r2)) { SETERR("path too long"); ok = false; break; }
        struct stat st;
        if (lstat(full, &st) != 0) { SETERR("cannot read %s", r2); ok = false; break; }
        if (S_ISLNK(st.st_mode)) { SETERR("\"%s\" is a link; cartridges may only contain real files", r2); ok = false; break; }
        if (S_ISDIR(st.st_mode)) { ok = walk(root, r2, L, depth + 1, err, errlen); continue; }
        if (!S_ISREG(st.st_mode)) continue;
        if (is_kbx_name(r2)) continue;   /* a cartridge packed earlier, often this one: not one of its files */
        if ((uint64_t)st.st_size > KB_CART_MAX_FILE) { SETERR("\"%s\" is larger than 16 MB", r2); ok = false; break; }
        if (L->n >= KB_CART_MAX_ENTRIES) { SETERR("more than %d files", KB_CART_MAX_ENTRIES); ok = false; break; }
        if (L->n == L->cap) {
            int nc = L->cap ? L->cap * 2 : 64;
            void *np = realloc(L->paths, (size_t)nc * sizeof *L->paths);
            if (!np) { SETERR("out of memory"); ok = false; break; }
            L->paths = np;
            L->cap = nc;
        }
        memcpy(L->paths[L->n++], r2, strlen(r2) + 1);   /* r2 passed kb_cart_path_ok: <= 127 bytes */
    }
    closedir(d);
    return ok;
}

static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }

bool kb_cart_pack(const char *folder, const char *out, char *err, size_t errlen) {
    kb_cart_result r;
    kb_cart *c = kb_cart_open(folder, &r, err, errlen);
    if (!c) return false;
    if (c->archive) { kb_cart_close(c); SETERR("%s is already an archive", folder); return false; }
    char root[PATH_MAX];
    snprintf(root, sizeof root, "%s", c->root_real);
    kb_cart_close(c);
    /* written next to it (a name no games folder shows) and renamed when it is whole: a full disk leaves the old one */
    char tmp[PATH_MAX];
    if (!is_kbx_name(out)) { SETERR("%s: the name must end in .kbx", out); return false; }
    const char *base = strrchr(out, '/');
    base = base ? base + 1 : out;
    if (snprintf(tmp, sizeof tmp, "%.*s.%s.new.kbx", (int)(base - out), out, base) >= (int)sizeof tmp) { SETERR("path too long"); return false; }
    pack_list L = { NULL, 0, 0 };
    if (!walk(root, "", &L, 0, err, errlen)) { free(L.paths); return false; }
    qsort(L.paths, (size_t)L.n, sizeof *L.paths, cmp_path);
    uint32_t dirsize = 0;
    for (int i = 0; i < L.n; i++) dirsize += 2u + (uint32_t)strlen(L.paths[i]) + 12u;
    uint8_t *dir = calloc(1, dirsize + 12);
    FILE *f = fopen(tmp, "wb");
    if (!dir || !f) { free(dir); if (f) { fclose(f); remove(tmp); } free(L.paths); SETERR("cannot write %s", out); return false; }
    memcpy(dir, "KBX1", 4);
    w32(dir + 4, (uint32_t)L.n);
    w32(dir + 8, dirsize);
    uint64_t off = 12u + dirsize;
    size_t p = 12;
    bool ok = fwrite(dir, 1, 12u + dirsize, f) == 12u + dirsize;   /* placeholder, rewritten below */
    for (int i = 0; ok && i < L.n; i++) {
        char full[PATH_MAX];
        if (!join(full, sizeof full, root, L.paths[i])) { SETERR("path too long"); ok = false; break; }
        FILE *in = fopen(full, "rb");
        if (!in) { SETERR("cannot read %s", L.paths[i]); ok = false; break; }
        uint8_t buf[65536];
        uint32_t crc = 0, size = 0;
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
            crc = crc32_buf(crc, buf, n);
            size += (uint32_t)n;
            if (fwrite(buf, 1, n, f) != n) { ok = false; break; }
        }
        fclose(in);
        if (off + size > KB_CART_MAX_ARCHIVE) { SETERR("cartridge larger than 256 MB"); ok = false; break; }
        size_t pl = strlen(L.paths[i]);
        dir[p] = (uint8_t)pl; dir[p + 1] = (uint8_t)(pl >> 8);
        memcpy(dir + p + 2, L.paths[i], pl);
        w32(dir + p + 2 + pl, (uint32_t)off);
        w32(dir + p + 6 + pl, size);
        w32(dir + p + 10 + pl, crc);
        p += 2 + pl + 12;
        off += size;
    }
    if (ok) ok = fseek(f, 0, SEEK_SET) == 0 && fwrite(dir, 1, 12u + dirsize, f) == 12u + dirsize;
    if (fclose(f) != 0) ok = false;
    free(dir);
    free(L.paths);
    if (!ok) { remove(tmp); if (err && errlen && !err[0]) SETERR("write error (is the disk full?)"); return false; }
    /* read it back: the result must open as a valid cartridge */
    kb_cart *chk = kb_cart_open(tmp, &r, err, errlen);
    if (!chk) { remove(tmp); return false; }
    kb_cart_close(chk);
    if (rename(tmp, out) != 0) { SETERR("cannot write %s: %s", out, strerror(errno)); remove(tmp); return false; }
    return true;
}

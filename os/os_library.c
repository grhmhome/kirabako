/* Kirabako OS — software library model. */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "os_library.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

const char *os_sw_type_name(os_sw_type t) {
    static const char *const n[] = { "Game", "Application", "Demo", "Utility" };
    return ((int)t >= 0 && t < OS_SW_TYPE_COUNT) ? n[t] : "Software";
}

const char *os_sort_name(os_sort s) {
    static const char *const n[] = { "A-Z", "TYPE", "RECENT" };
    return ((int)s >= 0 && s < OS_SORT_COUNT) ? n[s] : "?";
}

static int ci_cmp(const char *a, const char *b) {
    for (; *a && *b; a++, b++) {
        int d = tolower((unsigned char)*a) - tolower((unsigned char)*b);
        if (d) return d;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

/* names are typed and drawn in plain ASCII: accented letters lose their accent, typographic quotes and dashes become
 * plain ones ("Pok\xC3\xA9mon" is "Pokemon"). Returns "" for what has no plain form; *used is its length in bytes. */
static const char *plain_letter(const unsigned char *s, int *used) {
    static const char *const latin[64] = {   /* U+00C0 .. U+00FF */
        "A", "A", "A", "A", "A", "A", "AE", "C", "E", "E", "E", "E", "I", "I", "I", "I",
        "D", "N", "O", "O", "O", "O", "O", "x", "O", "U", "U", "U", "U", "Y", "Th", "ss",
        "a", "a", "a", "a", "a", "a", "ae", "c", "e", "e", "e", "e", "i", "i", "i", "i",
        "d", "n", "o", "o", "o", "o", "o", "/", "o", "u", "u", "u", "u", "y", "th", "y",
    };
    *used = 1;
    if (s[0] < 0xC2 || (s[1] & 0xC0) != 0x80) return "";
    if (s[0] < 0xE0) {
        *used = 2;
        return s[0] == 0xC3 ? latin[s[1] & 0x3F] : "";
    }
    if (s[0] < 0xF0 && (s[2] & 0xC0) == 0x80) {
        *used = 3;
        if (s[0] != 0xE2 || s[1] != 0x80) return "";
        return s[2] == 0x93 || s[2] == 0x94 ? "-" : s[2] == 0x98 || s[2] == 0x99 ? "'" : s[2] == 0x9C || s[2] == 0x9D ? "\"" : s[2] == 0xA6 ? "..." : "";
    }
    return "";
}

void os_name_sanitize(const char *s, char *out, size_t cap) {
    if (!out || !cap) return;
    out[0] = '\0';
    if (!s) return;
    size_t n = 0;
    while (*s == ' ') s++;
    for (int used = 1; *s && n + 1 < cap && n < OS_NAME_MAX - 1; s += used) {
        unsigned char c = (unsigned char)*s;
        used = 1;
        if (c >= 32 && c <= 126) out[n++] = (char)c;
        else if (c == '\n' || c == '\r' || c == '\t') out[n++] = ' ';
        else if (c >= 0x80)
            for (const char *p = plain_letter((const unsigned char *)s, &used); *p && n + 1 < cap && n < OS_NAME_MAX - 1; p++) out[n++] = *p;
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = '\0';
}

bool os_name_valid(const char *s) {
    if (!s || !*s) return false;
    char tmp[OS_NAME_MAX + 8];
    size_t len = strlen(s);
    if (len >= OS_NAME_MAX) return false;
    os_name_sanitize(s, tmp, sizeof tmp);
    return strcmp(tmp, s) == 0 && tmp[0];
}

void os_lib_init_defaults(os_library *lib) {
    memset(lib, 0, sizeof *lib);
    static const char *const d[] = { "Games", "Applications", "Demos", "Utilities", OS_UNSORTED };
    for (int i = 0; i < 5; i++) {
        snprintf(lib->folders[i].name, OS_NAME_MAX, "%s", d[i]);
        lib->folders[i].system = (i == 4);
    }
    lib->nfolders = 5;
    lib->last_folder = -1;
}

int os_lib_folder_find(const os_library *lib, const char *name) {
    if (!name) return -1;
    for (int i = 0; i < lib->nfolders; i++)
        if (!ci_cmp(lib->folders[i].name, name)) return i;
    return -1;
}

int os_lib_folder_unsorted(const os_library *lib) {
    for (int i = 0; i < lib->nfolders; i++) if (lib->folders[i].system) return i;
    return -1;
}

static void away_add(os_library *lib, const char *id, const char *name, int folder, uint32_t last_played) {
    int at = 0;
    while (at < lib->naway && strcmp(lib->away[at].id, id)) at++;
    if (at == lib->naway && lib->naway == OS_MAX_AWAY) at = 0;   /* full: the oldest makes room */
    if (at < lib->naway) { memmove(&lib->away[at], &lib->away[at + 1], (size_t)(lib->naway - at - 1) * sizeof lib->away[0]); lib->naway--; }
    os_away *a = &lib->away[lib->naway++];
    memset(a, 0, sizeof *a);
    snprintf(a->id, sizeof a->id, "%s", id);
    snprintf(a->name, sizeof a->name, "%s", name);
    a->folder = folder;
    a->last_played = last_played;
}

int os_lib_folder_create(os_library *lib, const char *name) {
    if (!os_name_valid(name) || os_lib_folder_find(lib, name) >= 0 || lib->nfolders >= OS_MAX_FOLDERS) return -1;
    int u = os_lib_folder_unsorted(lib);
    /* keep Unsorted last: insert before it */
    int at = u >= 0 ? u : lib->nfolders;
    for (int i = lib->nfolders; i > at; i--) lib->folders[i] = lib->folders[i - 1];
    for (int k = 0; k < lib->nitems; k++) if (lib->items[k].folder >= at) lib->items[k].folder++;
    for (int k = 0; k < lib->naway; k++) if (lib->away[k].folder >= at) lib->away[k].folder++;
    if (lib->last_folder >= at) lib->last_folder++;
    memset(&lib->folders[at], 0, sizeof lib->folders[at]);
    snprintf(lib->folders[at].name, OS_NAME_MAX, "%s", name);
    lib->nfolders++;
    return at;
}

bool os_lib_folder_rename(os_library *lib, int f, const char *name) {
    if (f < 0 || f >= lib->nfolders || lib->folders[f].system || !os_name_valid(name)) return false;
    int other = os_lib_folder_find(lib, name);
    if (other >= 0 && other != f) return false;
    snprintf(lib->folders[f].name, OS_NAME_MAX, "%s", name);
    return true;
}

int os_lib_folder_delete(os_library *lib, int f) {
    if (f < 0 || f >= lib->nfolders || lib->folders[f].system) return -1;
    int u = os_lib_folder_unsorted(lib);
    if (u < 0) return -1;
    int moved = 0;
    for (int k = 0; k < lib->nitems; k++)
        if (lib->items[k].folder == f) { lib->items[k].folder = u; moved++; }
    for (int k = 0; k < lib->naway; k++) if (lib->away[k].folder == f) lib->away[k].folder = u;
    for (int i = f; i < lib->nfolders - 1; i++) lib->folders[i] = lib->folders[i + 1];
    lib->nfolders--;
    for (int k = 0; k < lib->nitems; k++) if (lib->items[k].folder > f) lib->items[k].folder--;
    for (int k = 0; k < lib->naway; k++) if (lib->away[k].folder > f) lib->away[k].folder--;
    if (lib->last_folder == f) { lib->last_folder = -1; lib->last_index = 0; }
    else if (lib->last_folder > f) lib->last_folder--;
    return moved;
}

int os_lib_folder_count(const os_library *lib, int f) {
    int n = 0;
    for (int k = 0; k < lib->nitems; k++) n += lib->items[k].folder == f;
    return n;
}

int os_lib_item_find(const os_library *lib, const char *id) {
    if (!id) return -1;
    for (int k = 0; k < lib->nitems; k++) if (!strcmp(lib->items[k].id, id)) return k;
    return -1;
}

int os_lib_add_item(os_library *lib, const os_item *proto, const char *default_folder) {
    if (!proto || !proto->id[0]) return -1;
    int k = os_lib_item_find(lib, proto->id);
    if (k >= 0) return k;
    if (lib->nitems >= OS_MAX_ITEMS) return -1;
    int back = 0;
    while (back < lib->naway && strcmp(lib->away[back].id, proto->id)) back++;
    int f = back < lib->naway ? lib->away[back].folder : os_lib_folder_find(lib, default_folder);
    if (f < 0 && default_folder) f = os_lib_folder_create(lib, default_folder);
    if (f < 0) f = os_lib_folder_unsorted(lib);
    os_item *it = &lib->items[lib->nitems];
    *it = *proto;
    os_name_sanitize(proto->name, it->name, sizeof it->name);
    if (!it->name[0]) snprintf(it->name, sizeof it->name, "Untitled");
    memcpy(it->original_name, it->name, sizeof it->original_name);
    it->folder = f;
    it->last_played = 0;
    if (back < lib->naway) {
        it->last_played = lib->away[back].last_played;
        if (lib->away[back].name[0]) memcpy(it->name, lib->away[back].name, sizeof it->name);
        memmove(&lib->away[back], &lib->away[back + 1], (size_t)(lib->naway - back - 1) * sizeof lib->away[0]);
        lib->naway--;
    }
    return lib->nitems++;
}

bool os_lib_item_remove(os_library *lib, int k) {
    if (k < 0 || k >= lib->nitems) return false;
    const os_item *it = &lib->items[k];
    away_add(lib, it->id, strcmp(it->name, it->original_name) ? it->name : "", it->folder, it->last_played);
    memmove(&lib->items[k], &lib->items[k + 1], (size_t)(lib->nitems - k - 1) * sizeof lib->items[0]);
    lib->nitems--;
    return true;
}

void os_lib_item_refresh(os_library *lib, int k, const os_item *p) {
    if (k < 0 || k >= lib->nitems || !p) return;
    os_item *it = &lib->items[k];
    bool renamed = strcmp(it->name, it->original_name) != 0;
    os_name_sanitize(p->name, it->original_name, sizeof it->original_name);
    if (!it->original_name[0]) snprintf(it->original_name, sizeof it->original_name, "Untitled");
    if (!renamed) memcpy(it->name, it->original_name, sizeof it->name);
    memcpy(it->developer, p->developer, sizeof it->developer);
    memcpy(it->version, p->version, sizeof it->version);
    memcpy(it->description, p->description, sizeof it->description);
    it->type = p->type;
}

bool os_lib_item_rename(os_library *lib, int k, const char *name) {
    if (k < 0 || k >= lib->nitems || !name) return false;
    if (!name[0]) { memcpy(lib->items[k].name, lib->items[k].original_name, OS_NAME_MAX); return true; }
    if (!os_name_valid(name)) return false;
    snprintf(lib->items[k].name, OS_NAME_MAX, "%s", name);
    return true;
}

bool os_lib_item_move(os_library *lib, int k, int f) {
    if (k < 0 || k >= lib->nitems || f < 0 || f >= lib->nfolders) return false;
    lib->items[k].folder = f;
    return true;
}

void os_lib_mark_played(os_library *lib, int k) {
    if (k < 0 || k >= lib->nitems) return;
    lib->items[k].last_played = ++lib->play_counter;
}

static const os_library *g_sort_lib;
static int cmp_items(const void *pa, const void *pb) {
    const os_item *a = &g_sort_lib->items[*(const int *)pa], *b = &g_sort_lib->items[*(const int *)pb];
    int d = 0;
    if (g_sort_lib->sort == OS_SORT_TYPE) d = (int)a->type - (int)b->type;
    else if (g_sort_lib->sort == OS_SORT_RECENT) d = (a->last_played < b->last_played) - (a->last_played > b->last_played);
    if (!d) d = ci_cmp(a->name, b->name);
    if (!d) d = strcmp(a->id, b->id);
    return d;
}

int os_lib_folder_items(const os_library *lib, int f, int *out, int max) {
    int n = 0;
    for (int k = 0; k < lib->nitems && n < max; k++) if (lib->items[k].folder == f) out[n++] = k;
    g_sort_lib = lib;
    qsort(out, (size_t)n, sizeof *out, cmp_items);
    return n;
}

/* ------------------------------------------------------------- persistence */
int os_lib_save(const os_library *lib, char *buf, size_t cap) {
    size_t w = 0;
#define PUT(...) do { int _n = snprintf(buf + w, cap - w, __VA_ARGS__); if (_n < 0 || (size_t)_n >= cap - w) return -1; w += (size_t)_n; } while (0)
    if (!buf || cap < 64) return -1;
    PUT("kirabako-library\t1\n");
    PUT("sort\t%d\n", (int)lib->sort);
    PUT("counter\t%u\n", (unsigned)lib->play_counter);
    PUT("last\t%d\t%d\n", lib->last_folder, lib->last_index);
    for (int i = 0; i < lib->nfolders; i++) PUT("folder\t%d\t%s\n", lib->folders[i].system ? 1 : 0, lib->folders[i].name);
    for (int k = 0; k < lib->nitems; k++) {
        const os_item *it = &lib->items[k];
        bool renamed = strcmp(it->name, it->original_name) != 0;
        PUT("item\t%s\t%d\t%u\t%s\n", it->id, it->folder, (unsigned)it->last_played, renamed ? it->name : "");
    }
    for (int k = 0; k < lib->naway; k++)
        PUT("item\t%s\t%d\t%u\t%s\n", lib->away[k].id, lib->away[k].folder, (unsigned)lib->away[k].last_played, lib->away[k].name);
#undef PUT
    return (int)w;
}

/* split a line on tabs in place; returns field count */
static int split_tabs(char *line, char **f, int max) {
    int n = 0;
    f[n++] = line;
    for (char *p = line; *p && n < max; p++)
        if (*p == '\t') { *p = '\0'; f[n++] = p + 1; }
    return n;
}

bool os_lib_load(os_library *lib, const char *text, size_t len) {
    if (!text || len > 256 * 1024) return false;
    char *copy = (char *)malloc(len + 1);
    if (!copy) return false;
    memcpy(copy, text, len);
    copy[len] = '\0';
    bool ok = false, have_folders = false;
    os_folder folders[OS_MAX_FOLDERS];
    int nf = 0;
    char *save = copy, *line;
    int lineno = 0;
    while ((line = save) != NULL) {
        char *nl = strchr(line, '\n');
        if (nl) { *nl = '\0'; save = nl + 1; } else save = NULL;
        size_t l = strlen(line);
        if (l && line[l - 1] == '\r') line[l - 1] = '\0';
        char *f[6];
        int n = split_tabs(line, f, 6);
        lineno++;
        if (lineno == 1) { if (n < 2 || (strcmp(f[0], "kirabako-library") && strcmp(f[0], "kawaii-library")) || atoi(f[1]) != 1) break; ok = true; continue; }
        if (!strcmp(f[0], "sort") && n >= 2) { int s = atoi(f[1]); if (s >= 0 && s < OS_SORT_COUNT) lib->sort = (os_sort)s; }
        else if (!strcmp(f[0], "counter") && n >= 2) lib->play_counter = (uint32_t)strtoul(f[1], NULL, 10);
        else if (!strcmp(f[0], "last") && n >= 3) { lib->last_folder = atoi(f[1]); lib->last_index = atoi(f[2]); }
        else if (!strcmp(f[0], "folder") && n >= 3 && nf < OS_MAX_FOLDERS) {
            char nm[OS_NAME_MAX];
            os_name_sanitize(f[2], nm, sizeof nm);
            if (!nm[0]) continue;
            bool dup = false;
            for (int i = 0; i < nf; i++) if (!ci_cmp(folders[i].name, nm)) dup = true;
            if (dup) continue;
            memset(&folders[nf], 0, sizeof folders[nf]);
            snprintf(folders[nf].name, OS_NAME_MAX, "%s", nm);
            folders[nf].system = !strcmp(nm, OS_UNSORTED);
            nf++;
            have_folders = true;
        }
    }
    if (ok && have_folders) {
        /* make sure exactly one Unsorted exists, last */
        int u = -1;
        for (int i = 0; i < nf; i++) if (folders[i].system) u = i;
        if (u < 0 && nf < OS_MAX_FOLDERS) { memset(&folders[nf], 0, sizeof folders[nf]); snprintf(folders[nf].name, OS_NAME_MAX, OS_UNSORTED); folders[nf].system = true; nf++; }
        /* remap current items by folder name before replacing the folder table */
        char cur[OS_MAX_ITEMS][OS_NAME_MAX];
        for (int k = 0; k < lib->nitems; k++) snprintf(cur[k], OS_NAME_MAX, "%s", lib->folders[lib->items[k].folder].name);
        memcpy(lib->folders, folders, sizeof(os_folder) * (size_t)nf);
        lib->nfolders = nf;
        int un = os_lib_folder_unsorted(lib);
        for (int k = 0; k < lib->nitems; k++) {
            int fi = os_lib_folder_find(lib, cur[k]);
            lib->items[k].folder = fi >= 0 ? fi : un;
        }
    }
    /* second pass: items (need the final folder table) */
    if (ok) {
        memcpy(copy, text, len);
        copy[len] = '\0';
        save = copy;
        while ((line = save) != NULL) {
            char *nl = strchr(line, '\n');
            if (nl) { *nl = '\0'; save = nl + 1; } else save = NULL;
            size_t l = strlen(line);
            if (l && line[l - 1] == '\r') line[l - 1] = '\0';
            char *f[6];
            int n = split_tabs(line, f, 6);
            if (strcmp(f[0], "item") || n < 5) continue;
            int k = os_lib_item_find(lib, f[1]);
            int fi = atoi(f[2]);
            if (k < 0) {   /* not installed at the moment */
                if (f[1][0] && strlen(f[1]) < OS_ID_MAX && !strchr(f[1], ' '))
                    away_add(lib, f[1], os_name_valid(f[4]) ? f[4] : "", fi >= 0 && fi < lib->nfolders ? fi : os_lib_folder_unsorted(lib), (uint32_t)strtoul(f[3], NULL, 10));
                continue;
            }
            if (fi >= 0 && fi < lib->nfolders) lib->items[k].folder = fi;
            lib->items[k].last_played = (uint32_t)strtoul(f[3], NULL, 10);
            if (f[4][0] && os_name_valid(f[4])) snprintf(lib->items[k].name, OS_NAME_MAX, "%s", f[4]);
        }
    }
    if (lib->last_folder < -1 || lib->last_folder >= lib->nfolders) { lib->last_folder = -1; lib->last_index = 0; }
    if (lib->last_index < 0) lib->last_index = 0;
    free(copy);
    return ok;
}

bool os_file_write(const char *path, const char *data, size_t len) {
    if (!path || !data) return false;
    char tmp[1100];
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) return false;
    size_t have;
    char *now = os_file_read(path, len + 1, &have);   /* the card is spared what it holds already */
    bool same = now && have == len && !memcmp(now, data, len);
    free(now);
    if (same) return true;
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    /* on the card before it takes the old file's place: when the battery gives up in between, the old one is still there */
    if (fflush(f) != 0) ok = false;
    if (ok && fsync(fileno(f)) != 0 && errno != EINVAL && errno != ENOTSUP) ok = false;
    if (fclose(f) != 0) ok = false;
    if (ok && rename(tmp, path) != 0) ok = false;
    if (!ok) remove(tmp);
    return ok;
}

char *os_file_read(const char *path, size_t max, size_t *len_out) {
    if (!path) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = (char *)malloc(max + 1);
    if (!buf) { fclose(f); return NULL; }
    size_t n = fread(buf, 1, max, f);
    fclose(f);
    buf[n] = '\0';
    if (len_out) *len_out = n;
    return buf;
}

/* Kirabako Studio: the Lua API for the code editor (see st_api.h). */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_api.h"
#include "kbs_api.h"   /* KBS_LUA_API, KBS_GAME_API: docs/LUA_API.md and studio/learn/api_game.txt, made by CMake */

#define MAX_ENTRIES 700
static st_api_entry *E;
static int N = -1;

static int cmp_entry(const void *a, const void *b) { return strcmp(((const st_api_entry *)a)->name, ((const st_api_entry *)b)->name); }

/* the name of a signature: up to "(", " " or "[" */
static void name_of(const char *sig, char *out, size_t cap) {
    size_t n = 0;
    while (sig[n] && sig[n] != '(' && sig[n] != ' ' && sig[n] != '[' && sig[n] != ',' && n + 1 < cap) n++;
    memcpy(out, sig, n);
    out[n] = 0;
}

/* plain text from markdown: no backticks or asterisks, ";" kept */
static void plain(const char *s, size_t n, char *out, size_t cap) {
    size_t o = 0;
    for (size_t i = 0; i < n && o + 1 < cap; i++) {
        if (s[i] == '`' || s[i] == '*') continue;
        if (s[i] == '\\' && i + 1 < n) { out[o++] = s[++i]; continue; }
        out[o++] = s[i];
    }
    while (o > 0 && out[o - 1] == ' ') o--;
    out[o] = 0;
    char *p = out;
    while (*p == ' ') p++;
    if (p != out) memmove(out, p, strlen(p) + 1);
}

static void add(const char *sig, size_t sl, const char *doc) {
    if (N >= MAX_ENTRIES) return;
    st_api_entry *e = &E[N];
    plain(sig, sl, e->sig, sizeof e->sig);
    name_of(e->sig, e->name, sizeof e->name);
    if (!e->name[0]) return;
    for (int i = 0; i < N; i++)
        if (!strcmp(E[i].name, e->name)) return;   /* the first description of a name is kept */
    snprintf(e->doc, sizeof e->doc, "%s", doc);
    N++;
}

/* a row of a table in LUA_API.md: | `sig`, `sig` | what it does | */
static void md_row(const char *line, size_t len) {
    if (len < 4 || line[0] != '|' || line[1] != ' ' || line[2] != '`') return;
    const char *cell2 = NULL;
    bool code = false;
    for (size_t i = 1; i < len; i++) {
        if (line[i] == '`') code = !code;
        if (!code && line[i] == '|') { cell2 = line + i + 1; break; }
    }
    if (!cell2) return;
    size_t dl = (size_t)(line + len - cell2);
    while (dl > 0 && (cell2[dl - 1] == '|' || cell2[dl - 1] == ' ' || cell2[dl - 1] == '\r')) dl--;
    char doc[320];
    plain(cell2, dl, doc, sizeof doc);
    for (const char *p = line + 1; p < cell2; p++) {   /* each code span in the first cell */
        if (*p != '`') continue;
        const char *q = memchr(p + 1, '`', (size_t)(cell2 - p - 1));
        if (!q) break;
        size_t sl = (size_t)(q - p - 1);
        bool callable = sl > 0 && (isalpha((unsigned char)p[1]) || p[1] == '_');
        if (callable) add(p + 1, sl, doc);
        p = q;
    }
}

static void load(void) {
    if (N >= 0) return;
    E = calloc(MAX_ENTRIES, sizeof *E);
    N = 0;
    if (!E) return;
    const char *t = (const char *)KBS_GAME_API;
    while (*t) {   /* "sig ::: doc" */
        const char *nl = strchr(t, '\n');
        size_t len = nl ? (size_t)(nl - t) : strlen(t);
        const char *sep = len > 5 ? strstr(t, " ::: ") : NULL;
        if (t[0] != '#' && sep && sep < t + len) {
            char doc[320];
            plain(sep + 5, (size_t)(t + len - sep - 5), doc, sizeof doc);
            add(t, (size_t)(sep - t), doc);
        }
        t += len + (nl ? 1 : 0);
    }
    t = (const char *)KBS_LUA_API;
    while (*t) {
        const char *nl = strchr(t, '\n');
        size_t len = nl ? (size_t)(nl - t) : strlen(t);
        md_row(t, len);
        t += len + (nl ? 1 : 0);
    }
    qsort(E, (size_t)N, sizeof *E, cmp_entry);
}

int st_api_count(void) { load(); return N; }
const st_api_entry *st_api_get(int i) { load(); return i >= 0 && i < N ? &E[i] : NULL; }

int st_api_find(const char *name) {
    load();
    int lo = 0, hi = N - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = strcmp(E[mid].name, name);
        if (!c) return mid;
        if (c < 0) lo = mid + 1;
        else hi = mid - 1;
    }
    return -1;
}

int st_api_complete(const char *prefix, int *out, int max) {
    load();
    int n = 0;
    size_t pl = strlen(prefix);
    if (!pl) return 0;
    if (prefix[0] == ':') {   /* a method: any object's */
        for (int i = 0; i < N && n < max; i++) {
            const char *c = strchr(E[i].name, ':');
            if (c && !strncmp(c, prefix, pl)) {
                bool dup = false;   /* the same method name of two kinds of object: once */
                for (int k = 0; k < n; k++) dup |= !strcmp(strchr(E[out[k]].name, ':'), c);
                if (!dup) out[n++] = i;
            }
        }
        return n;
    }
    for (int i = 0; i < N && n < max; i++)
        if (!strncmp(E[i].name, prefix, pl) && strlen(E[i].name) > pl) out[n++] = i;
    return n;
}

bool st_api_known(const char *name) {
    load();
    if (st_api_find(name) >= 0) return true;
    size_t l = strlen(name);
    for (int i = 0; i < N; i++)   /* a table of the API: kb.scene, kb.d3 */
        if (!strncmp(E[i].name, name, l) && (E[i].name[l] == '.' || E[i].name[l] == ':')) return true;
    return false;
}

static int distance(const char *a, const char *b) {
    int la = (int)strlen(a), lb = (int)strlen(b);
    if (la > 63 || lb > 63) return 99;
    int d[64][64];
    for (int i = 0; i <= la; i++) d[i][0] = i;
    for (int j = 0; j <= lb; j++) d[0][j] = j;
    for (int i = 1; i <= la; i++)
        for (int j = 1; j <= lb; j++) {
            int c = d[i - 1][j - 1] + (a[i - 1] != b[j - 1]);
            if (d[i - 1][j] + 1 < c) c = d[i - 1][j] + 1;
            if (d[i][j - 1] + 1 < c) c = d[i][j - 1] + 1;
            d[i][j] = c;
        }
    return d[la][lb];
}

int st_api_nearest(const char *name) {
    load();
    const char *dot = strrchr(name, '.');
    size_t root = dot ? (size_t)(dot - name) + 1 : 0;
    int best = -1, bd = 4;
    for (int i = 0; i < N; i++) {
        if (root && strncmp(E[i].name, name, root)) continue;
        if (strchr(E[i].name + root, '.')) continue;   /* the same depth */
        int d = distance(E[i].name + root, name + root);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static bool ident(int c) { return isalnum(c) || c == '_'; }

int st_api_word_before(const char *code, int pos, char *out, int cap) {
    int s = pos;
    while (s > 0 && (ident((unsigned char)code[s - 1]) || code[s - 1] == '.' || code[s - 1] == ':')) s--;
    while (s < pos && code[s] == '.') s++;
    int n = pos - s;
    if (n >= cap) n = cap - 1;
    memcpy(out, code + s, (size_t)n);
    out[n] = 0;
    return s;
}

/* is pos inside a string or a comment on its line? */
static bool in_text(const char *code, int line_start, int pos) {
    char q = 0;
    for (int i = line_start; i < pos; i++) {
        if (q) { if (code[i] == '\\') i++; else if (code[i] == q) q = 0; continue; }
        if (code[i] == '-' && code[i + 1] == '-') return true;
        if (code[i] == '"' || code[i] == '\'') q = code[i];
    }
    return q != 0;
}

bool st_api_in_text(const char *code, int pos) {
    int ls = pos;
    while (ls > 0 && code[ls - 1] != '\n') ls--;
    return in_text(code, ls, pos);
}

int st_api_call_at(const char *code, int pos, int *arg) {
    int ls = pos;
    while (ls > 0 && code[ls - 1] != '\n') ls--;
    if (in_text(code, ls, pos)) return -1;
    int depth = 0, commas = 0;
    char q = 0;
    /* scan back for the unclosed "(" (strings on the line skipped by a forward pass first) */
    int open = -1;
    for (int i = pos - 1; i >= ls; i--) {
        char c = code[i];
        if (q) { if (c == q) q = 0; continue; }
        if (c == '"' || c == '\'') { q = c; continue; }
        if (c == ')') depth++;
        else if (c == '(') {
            if (depth == 0) { open = i; break; }
            depth--;
        } else if (c == ',' && depth == 0) commas++;
    }
    if (open < 0) return -1;
    char name[80];
    st_api_word_before(code, open, name, sizeof name);
    if (!name[0]) return -1;
    int e = st_api_find(name);
    if (e < 0) {   /* obj:method( — any object's method of that name */
        const char *c = strchr(name, ':');
        if (c) {
            int hits[4];
            if (st_api_complete(c, hits, 4) > 0 && !strcmp(strchr(E[hits[0]].name, ':'), c)) e = hits[0];
        }
    }
    if (e >= 0 && arg) *arg = commas;
    return e;
}

int st_api_lint(const char *code, st_api_warning *out, int max) {
    load();
    int n = 0, line = 1;
    bool long_comment = false;
    for (int i = 0; code[i] && n < max; i++) {
        char c = code[i];
        if (c == '\n') { line++; continue; }
        if (long_comment) {
            if (c == ']' && code[i + 1] == ']') { long_comment = false; i++; }
            continue;
        }
        if (c == '-' && code[i + 1] == '-') {
            if (code[i + 2] == '[' && code[i + 3] == '[') { long_comment = true; i += 3; continue; }
            while (code[i + 1] && code[i + 1] != '\n') i++;
            continue;
        }
        if (c == '"' || c == '\'') {
            char q = c;
            for (i++; code[i] && code[i] != q && code[i] != '\n'; i++)
                if (code[i] == '\\' && code[i + 1]) i++;
            if (!code[i]) break;   /* the script ends inside it (being typed) */
            if (code[i] == '\n') line++;
            continue;
        }
        if (c == '[' && code[i + 1] == '[') {
            for (i += 2; code[i] && !(code[i] == ']' && code[i + 1] == ']'); i++)
                if (code[i] == '\n') line++;
            if (!code[i]) break;
            i++;
            continue;
        }
        bool start = (ident((unsigned char)c)) && (i == 0 || (!ident((unsigned char)code[i - 1]) && code[i - 1] != '.' && code[i - 1] != ':'));
        if (!start) continue;
        int j = i;
        while (ident((unsigned char)code[j]) || (code[j] == '.' && ident((unsigned char)code[j + 1]))) j++;
        char name[80];
        int len = j - i < 79 ? j - i : 79;
        memcpy(name, code + i, (size_t)len);
        name[len] = 0;
        bool api = !strncmp(name, "kb.", 3) || !strncmp(name, "game.", 5);
        bool assigned = false;   /* game.data.x = ..., your own fields: not the API's */
        {
            int k = j;
            while (code[k] == ' ') k++;
            assigned = code[k] == '=' && code[k + 1] != '=';
        }
        if (api && !assigned && !st_api_known(name)) {
            /* game.data.anything and game.player.anything are the script's own */
            bool own = !strncmp(name, "game.data.", 10) || !strncmp(name, "game.player.", 12);
            /* a known table followed by your own key (kb.d3.something.x) is checked only to the known part */
            char part[80];
            snprintf(part, sizeof part, "%s", name);
            char *last = strrchr(part, '.');
            while (!own && last && last > part) {
                *last = 0;
                if (st_api_find(part) >= 0) { own = true; break; }   /* a value of the API with fields of its own */
                last = strrchr(part, '.');
            }
            if (!own) {
                st_api_warning *w = &out[n++];
                w->line = line;
                int near = st_api_nearest(name);
                if (near >= 0) snprintf(w->msg, sizeof w->msg, "%s is not part of Kirabako: did you mean %s?", name, E[near].name);
                else snprintf(w->msg, sizeof w->msg, "%s is not part of Kirabako", name);
            }
        }
        i = j - 1;
    }
    return n;
}

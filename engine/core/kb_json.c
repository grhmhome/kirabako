/* Strict, bounded JSON reader (see kb_json.h). */
#include "kirabako/kb_json.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct P {
    const char *s, *end;
    int line;
    kb_json *nodes;
    size_t nnodes, maxnodes;
    char *str, *str_end;
    kb_json_doc *doc;
} P;

static bool fail(P *p, const char *why) {
    if (!p->doc->error[0]) {
        snprintf(p->doc->error, sizeof p->doc->error, "%s", why);
        p->doc->error_line = p->line;
    }
    return false;
}

static void ws(P *p) {
    while (p->s < p->end) {
        char c = *p->s;
        if (c == '\n') { p->line++; p->s++; }
        else if (c == ' ' || c == '\t' || c == '\r') p->s++;
        else break;
    }
}

static kb_json *node(P *p, kb_json_type t) {
    if (p->nnodes >= p->maxnodes) { fail(p, "too many values"); return NULL; }
    kb_json *n = &p->nodes[p->nnodes++];
    memset(n, 0, sizeof *n);
    n->type = t;
    return n;
}

static int hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool put_utf8(P *p, unsigned cp) {
    char b[4];
    int n;
    if (cp < 0x80) { b[0] = (char)cp; n = 1; }
    else if (cp < 0x800) { b[0] = (char)(0xC0 | (cp >> 6)); b[1] = (char)(0x80 | (cp & 0x3F)); n = 2; }
    else if (cp < 0x10000) { b[0] = (char)(0xE0 | (cp >> 12)); b[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[2] = (char)(0x80 | (cp & 0x3F)); n = 3; }
    else { b[0] = (char)(0xF0 | (cp >> 18)); b[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); b[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); b[3] = (char)(0x80 | (cp & 0x3F)); n = 4; }
    if (p->str + n >= p->str_end) return fail(p, "string space exhausted");
    memcpy(p->str, b, (size_t)n);
    p->str += n;
    return true;
}

/* length of a valid UTF-8 sequence starting at s (0 if invalid) */
static int utf8_len(const unsigned char *s, const unsigned char *end) {
    unsigned c = s[0];
    int n;
    unsigned cp;
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; }
    else return 0;
    if (s + n > end) return 0;
    for (int i = 1; i < n; i++) { if ((s[i] & 0xC0) != 0x80) return 0; cp = (cp << 6) | (s[i] & 0x3F); }
    if ((n == 2 && cp < 0x80) || (n == 3 && cp < 0x800) || (n == 4 && (cp < 0x10000 || cp > 0x10FFFF))) return 0;   /* overlong / range */
    if (cp >= 0xD800 && cp <= 0xDFFF) return 0;
    return n;
}

static bool parse_string(P *p, const char **out, size_t *outlen) {
    if (p->s >= p->end || *p->s != '"') return fail(p, "expected a string");
    p->s++;
    char *start = p->str;
    while (p->s < p->end) {
        unsigned char c = (unsigned char)*p->s;
        if (c == '"') {
            p->s++;
            if (p->str >= p->str_end) return fail(p, "string space exhausted");
            *p->str++ = '\0';
            *out = start;
            *outlen = (size_t)(p->str - start - 1);
            return true;
        }
        if (c < 0x20) return fail(p, "control character in string");
        if (c == '\\') {
            if (p->s + 1 >= p->end) return fail(p, "unfinished escape");
            char e = p->s[1];
            p->s += 2;
            unsigned cp;
            switch (e) {
            case '"': cp = '"'; break;
            case '\\': cp = '\\'; break;
            case '/': cp = '/'; break;
            case 'b': cp = 8; break;
            case 'f': cp = 12; break;
            case 'n': cp = 10; break;
            case 'r': cp = 13; break;
            case 't': cp = 9; break;
            case 'u': {
                if (p->end - p->s < 4) return fail(p, "bad \\u escape");
                cp = 0;
                for (int i = 0; i < 4; i++) { int h = hexv(p->s[i]); if (h < 0) return fail(p, "bad \\u escape"); cp = cp * 16 + (unsigned)h; }
                p->s += 4;
                if (cp >= 0xD800 && cp <= 0xDBFF) {   /* surrogate pair */
                    if (p->end - p->s < 6 || p->s[0] != '\\' || p->s[1] != 'u') return fail(p, "lone surrogate");
                    unsigned lo = 0;
                    for (int i = 0; i < 4; i++) { int h = hexv(p->s[2 + i]); if (h < 0) return fail(p, "bad \\u escape"); lo = lo * 16 + (unsigned)h; }
                    if (lo < 0xDC00 || lo > 0xDFFF) return fail(p, "lone surrogate");
                    p->s += 6;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else if (cp >= 0xDC00 && cp <= 0xDFFF) return fail(p, "lone surrogate");
                if (cp == 0) return fail(p, "NUL in string");
                break;
            }
            default: return fail(p, "unknown escape");
            }
            if (!put_utf8(p, cp)) return false;
            continue;
        }
        int n = utf8_len((const unsigned char *)p->s, (const unsigned char *)p->end);
        if (!n) return fail(p, "invalid UTF-8");
        if (p->str + n >= p->str_end) return fail(p, "string space exhausted");
        memcpy(p->str, p->s, (size_t)n);
        p->str += n;
        p->s += n;
    }
    return fail(p, "unterminated string");
}

static bool parse_number(P *p, double *out) {
    const char *b = p->s;
    if (p->s < p->end && *p->s == '-') p->s++;
    if (p->s >= p->end) return fail(p, "bad number");
    if (*p->s == '0') p->s++;
    else if (*p->s >= '1' && *p->s <= '9') while (p->s < p->end && *p->s >= '0' && *p->s <= '9') p->s++;
    else return fail(p, "bad number");
    if (p->s < p->end && *p->s == '.') {
        p->s++;
        if (p->s >= p->end || *p->s < '0' || *p->s > '9') return fail(p, "bad number");
        while (p->s < p->end && *p->s >= '0' && *p->s <= '9') p->s++;
    }
    if (p->s < p->end && (*p->s == 'e' || *p->s == 'E')) {
        p->s++;
        if (p->s < p->end && (*p->s == '+' || *p->s == '-')) p->s++;
        if (p->s >= p->end || *p->s < '0' || *p->s > '9') return fail(p, "bad number");
        while (p->s < p->end && *p->s >= '0' && *p->s <= '9') p->s++;
    }
    size_t n = (size_t)(p->s - b);
    if (n > 63) return fail(p, "number too long");
    char tmp[64];
    memcpy(tmp, b, n);
    tmp[n] = '\0';
    double v = strtod(tmp, NULL);
    if (!isfinite(v)) return fail(p, "number out of range");
    *out = v;
    return true;
}

static bool lit(P *p, const char *w) {
    size_t n = strlen(w);
    if ((size_t)(p->end - p->s) < n || memcmp(p->s, w, n) != 0) return fail(p, "unexpected character");
    p->s += n;
    return true;
}

static kb_json *value(P *p, int depth);

static kb_json *container(P *p, int depth, bool object) {
    if (depth > KB_JSON_MAX_DEPTH) { fail(p, "nested too deeply"); return NULL; }
    kb_json *n = node(p, object ? KB_JSON_OBJECT : KB_JSON_ARRAY);
    if (!n) return NULL;
    p->s++;
    ws(p);
    kb_json *last = NULL;
    char close = object ? '}' : ']';
    if (p->s < p->end && *p->s == close) { p->s++; return n; }
    for (;;) {
        const char *key = NULL;
        size_t klen = 0;
        if (object) {
            if (!parse_string(p, &key, &klen)) return NULL;
            for (kb_json *c = n->child; c; c = c->next)
                if (!strcmp(c->key, key)) { fail(p, "duplicate key"); return NULL; }
            ws(p);
            if (p->s >= p->end || *p->s != ':') { fail(p, "expected ':'"); return NULL; }
            p->s++;
        }
        kb_json *v = value(p, depth + 1);
        if (!v) return NULL;
        v->key = key;
        if (last) last->next = v; else n->child = v;
        last = v;
        n->length++;
        ws(p);
        if (p->s >= p->end) { fail(p, object ? "unterminated object" : "unterminated array"); return NULL; }
        if (*p->s == ',') {
            p->s++;
            ws(p);
            if (p->s < p->end && *p->s == close) { fail(p, "a comma too many before this"); return NULL; }
            continue;
        }
        if (*p->s == close) { p->s++; return n; }
        fail(p, object ? "expected ',' or '}'" : "expected ',' or ']'");
        return NULL;
    }
}

static kb_json *value(P *p, int depth) {
    ws(p);
    if (p->s >= p->end) { fail(p, "unexpected end"); return NULL; }
    char c = *p->s;
    kb_json *n;
    switch (c) {
    case '{': return container(p, depth, true);
    case '[': return container(p, depth, false);
    case '"':
        n = node(p, KB_JSON_STRING);
        if (!n || !parse_string(p, &n->string, &n->length)) return NULL;
        return n;
    case 't': n = node(p, KB_JSON_BOOL); if (!n || !lit(p, "true")) return NULL; n->boolean = true; return n;
    case 'f': n = node(p, KB_JSON_BOOL); if (!n || !lit(p, "false")) return NULL; return n;
    case 'n': n = node(p, KB_JSON_NULL); if (!n || !lit(p, "null")) return NULL; return n;
    default:
        if (c == '-' || (c >= '0' && c <= '9')) {
            n = node(p, KB_JSON_NUMBER);
            if (!n || !parse_number(p, &n->number)) return NULL;
            return n;
        }
        fail(p, "unexpected character");
        return NULL;
    }
}

bool kb_json_parse(const char *text, size_t len, kb_json_doc *doc) {
    if (!doc) return false;
    memset(doc, 0, sizeof *doc);
    if (!text) { snprintf(doc->error, sizeof doc->error, "no data"); return false; }
    if (len > KB_JSON_MAX_INPUT) { snprintf(doc->error, sizeof doc->error, "file too large"); return false; }
    size_t maxnodes = len + 1 < KB_JSON_MAX_NODES ? len + 1 : KB_JSON_MAX_NODES;
    size_t strbytes = len + 2;
    doc->mem = malloc(maxnodes * sizeof(kb_json) + strbytes);
    if (!doc->mem) { snprintf(doc->error, sizeof doc->error, "out of memory"); return false; }
    P p = { text, text + len, 1, (kb_json *)doc->mem, 0, maxnodes, NULL, NULL, doc };
    p.str = (char *)doc->mem + maxnodes * sizeof(kb_json);
    p.str_end = p.str + strbytes;
    /* a UTF-8 byte-order mark is tolerated */
    if (len >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) p.s += 3;
    kb_json *root = value(&p, 0);
    if (root) {
        ws(&p);
        if (p.s != p.end) { fail(&p, "extra data after the value"); root = NULL; }
    }
    if (!root) return false;
    doc->root = root;
    return true;
}

void kb_json_free(kb_json_doc *doc) {
    if (!doc) return;
    free(doc->mem);
    doc->mem = NULL;
    doc->root = NULL;
}

const kb_json *kb_json_get(const kb_json *o, const char *key) {
    if (!o || o->type != KB_JSON_OBJECT || !key) return NULL;
    for (const kb_json *c = o->child; c; c = c->next) if (!strcmp(c->key, key)) return c;
    return NULL;
}

const kb_json *kb_json_at(const kb_json *a, size_t i) {
    if (!a || a->type != KB_JSON_ARRAY) return NULL;
    const kb_json *c = a->child;
    while (c && i--) c = c->next;
    return c;
}

const char *kb_json_string(const kb_json *v, const char *fb) { return v && v->type == KB_JSON_STRING ? v->string : fb; }
double kb_json_number(const kb_json *v, double fb) { return v && v->type == KB_JSON_NUMBER ? v->number : fb; }
bool kb_json_bool(const kb_json *v, bool fb) { return v && v->type == KB_JSON_BOOL ? v->boolean : fb; }

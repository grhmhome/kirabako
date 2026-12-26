/* Kirabako — a small, strict JSON reader for manifests and data files from untrusted cartridges.
 *
 * RFC 8259 JSON with hard limits: input size, node count and nesting depth are capped, strings must be
 * valid UTF-8 without control characters, duplicate object keys are rejected, numbers must be finite.
 * Errors carry a line number and a short reason. The whole document lives in one allocation. */
#ifndef KIRABAKO_KB_JSON_H
#define KIRABAKO_KB_JSON_H

#include "kb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kb_json_type { KB_JSON_NULL = 0, KB_JSON_BOOL, KB_JSON_NUMBER, KB_JSON_STRING, KB_JSON_ARRAY, KB_JSON_OBJECT } kb_json_type;

typedef struct kb_json kb_json;
struct kb_json {
    kb_json_type type;
    bool         boolean;
    double       number;
    const char  *string;     /* NUL-terminated UTF-8 (STRING) */
    size_t       length;     /* bytes in string, or number of children (ARRAY/OBJECT) */
    const char  *key;        /* member name when inside an object */
    kb_json     *child;      /* first element / member */
    kb_json     *next;       /* next sibling */
};

typedef struct kb_json_doc {
    kb_json *root;
    char     error[96];
    int      error_line;
    void    *mem;
} kb_json_doc;

#define KB_JSON_MAX_INPUT (1u << 20)   /* 1 MiB */
#define KB_JSON_MAX_NODES 20000
#define KB_JSON_MAX_DEPTH 32

/* Parse text[0..len). Returns false with doc->error set on any problem. Always call kb_json_free. */
bool kb_json_parse(const char *text, size_t len, kb_json_doc *doc);
void kb_json_free(kb_json_doc *doc);

const kb_json *kb_json_get(const kb_json *object, const char *key);   /* NULL if absent / not an object */
const kb_json *kb_json_at(const kb_json *array, size_t index);
const char    *kb_json_string(const kb_json *v, const char *fallback); /* fallback unless STRING */
double         kb_json_number(const kb_json *v, double fallback);
bool           kb_json_bool(const kb_json *v, bool fallback);

#ifdef __cplusplus
}
#endif
#endif

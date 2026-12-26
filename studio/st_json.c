/* Kirabako Studio: the engine's JSON reader with the project files' limits, and UTF-8 checks (see st_json.h). */
#include "st_json.h"

/* the same source, compiled again under other names and with room for project files */
#undef KB_JSON_MAX_INPUT
#undef KB_JSON_MAX_NODES
#define KB_JSON_MAX_INPUT ST_JSON_FILE_MAX
#define KB_JSON_MAX_NODES 600000
#define kb_json_parse  st_json_parse
#define kb_json_free   st_json_free_
#define kb_json_get    st_json_get_
#define kb_json_at     st_json_at_
#define kb_json_string st_json_string_
#define kb_json_number st_json_number_
#define kb_json_bool   st_json_bool_
#include "../engine/core/kb_json.c"

/* (a NUL is no part of a longer character, so this never reads past the end of the string) */
int st_utf8_len(const char *s) { return utf8_len((const unsigned char *)s, (const unsigned char *)s + 4); }

size_t st_utf8_clean(char *s, size_t len) {
    size_t o = 0;
    for (size_t i = 0; i < len;) {
        int n = utf8_len((const unsigned char *)s + i, (const unsigned char *)s + len);
        if (!n) { i++; continue; }
        if (o != i) memmove(s + o, s + i, (size_t)n);
        i += (size_t)n;
        o += (size_t)n;
    }
    return o;
}

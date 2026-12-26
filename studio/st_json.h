/* Kirabako Studio: reading the project's own JSON files. The engine's reader (kirabako/kb_json.h) is for manifests from
 * strangers and stops at 1 MB and 20,000 values; a 500×500 map or a long list of events is more than that. This is the
 * same reader with room for the largest project the Studio can make. Free the result with kb_json_free. */
#ifndef ST_JSON_H
#define ST_JSON_H
#include <stdbool.h>
#include <stddef.h>
#include "kirabako/kb_json.h"

#define ST_JSON_FILE_MAX (64u << 20)   /* bytes: a 1024×1024 map of four-digit tiles is 16 MB */

bool st_json_parse(const char *text, size_t len, kb_json_doc *doc);

/* bytes in the UTF-8 character at s, 0 if it is not one (a cut or damaged character) */
int st_utf8_len(const char *s);
/* takes out the bytes that are not UTF-8, in place; returns the new length */
size_t st_utf8_clean(char *s, size_t len);
#endif

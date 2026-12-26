/* Writes the Studio's two generated guides into a folder (docs/ in the source tree):
 *   kirabako-studio-guides <folder>
 * STUDIO_TUTORIAL.md (your first game, from studio/learn/tutorial.txt) and STUDIO_EVENTS.md (the event reference,
 * from studio/st_evref.c and the events compiler). The test studio_guides checks the shipped files match. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_evref.h"
#include "st_tutorial.h"

static bool write_file(const char *dir, const char *name, char *text) {
    char path[1200];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!text) { fprintf(stderr, "kirabako-studio-guides: out of memory\n"); return false; }
    FILE *f = fopen(path, "wb");
    bool ok = f && fwrite(text, 1, strlen(text), f) == strlen(text);
    if (f && fclose(f) != 0) ok = false;
    free(text);
    if (!ok) fprintf(stderr, "kirabako-studio-guides: cannot write %s\n", path);
    return ok;
}

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: kirabako-studio-guides <folder>\n"); return 2; }
    bool ok = write_file(argv[1], "STUDIO_TUTORIAL.md", st_tutorial_markdown());
    ok = write_file(argv[1], "STUDIO_EVENTS.md", st_evref_markdown()) && ok;
    return ok ? 0 : 1;
}

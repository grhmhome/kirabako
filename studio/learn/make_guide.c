/* Writes docs/LEARN_LUA.md from the Studio's Learn Lua lessons and cheat sheet:
 *   kirabako-studio-learn <file.md>
 * The test learn_guide checks the shipped guide is exactly what this writes. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "st_learn.h"

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: kirabako-studio-learn <file.md>\n"); return 2; }
    char *md = st_learn_markdown();
    if (!md) { fprintf(stderr, "kirabako-studio-learn: out of memory\n"); return 1; }
    FILE *f = fopen(argv[1], "wb");
    bool ok = f && fwrite(md, 1, strlen(md), f) == strlen(md);
    if (f && fclose(f) != 0) ok = false;
    free(md);
    if (!ok) { fprintf(stderr, "kirabako-studio-learn: cannot write %s\n", argv[1]); return 1; }
    return 0;
}

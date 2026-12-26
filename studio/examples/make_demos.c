/* Writes the Studio's quick example games into a folder (each a .kbproj):
 *
 *   kirabako-studio-demos <folder>          all of them: <folder>/Block Drop.kbproj, ...
 *   kirabako-studio-demos <folder> <name>   one of them (blocks, starfield, study, glade, crystal, racer, parade)
 *
 * The copies shipped with the Studio are in studio/assets/examples, made by this program (test: example_demos).
 * Lantern Meadow, the complete example, is made by kirabako-studio-example. */
#include <stdio.h>
#include <string.h>
#include "demos.h"

static const struct { const char *id, *folder; void (*make)(const char *dir); } DEMOS[] = {
    { "blocks", "Block Drop.kbproj", make_blocks },
    { "starfield", "Star Patrol.kbproj", make_starfield },
    { "study", "The Locked Study.kbproj", make_study },
    { "glade", "Hero of the Glade.kbproj", make_glade },
    { "crystal", "Crystal Quest.kbproj", make_crystal },
    { "racer", "Pebble Cup.kbproj", make_racer },
    { "parade", "Lantern Parade.kbproj", make_parade },
};

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) { fprintf(stderr, "usage: kirabako-studio-demos <folder> [blocks|starfield|study|glade|crystal|racer|parade]\n"); return 2; }
    int made = 0;
    for (size_t i = 0; i < sizeof DEMOS / sizeof DEMOS[0]; i++) {
        if (argc == 3 && strcmp(argv[2], DEMOS[i].id)) continue;
        char dir[1024];
        snprintf(dir, sizeof dir, "%s/%s", argv[1], DEMOS[i].folder);
        DEMOS[i].make(dir);
        printf("wrote %s\n", dir);
        made++;
    }
    if (!made) { fprintf(stderr, "kirabako-studio-demos: no example called %s\n", argv[2]); return 2; }
    return 0;
}

/* Writes the Studio's templates into a folder (each a .kbproj):
 *
 *   kirabako-studio-templates <folder>          all of them
 *   kirabako-studio-templates <folder> <name>   one of them (platformer, topdown, shmup, puzzle, garden3d)
 *
 * The copies shipped with the Studio are in studio/assets/templates, made by this program (test: template_projects).
 * The Start screen's New project makes a project from one of them. */
#include <stdio.h>
#include <string.h>
#include "templates.h"

static const struct { const char *id, *folder; void (*make)(const char *dir); } TEMPLATES[] = {
    { "platformer", "Platformer.kbproj", make_tpl_platformer },
    { "topdown", "Top-down adventure.kbproj", make_tpl_topdown },
    { "shmup", "Shoot-em-up.kbproj", make_tpl_shmup },
    { "puzzle", "Puzzle.kbproj", make_tpl_puzzle },
    { "garden3d", "3D garden.kbproj", make_tpl_garden3d },
};

int main(int argc, char **argv) {
    if (argc < 2 || argc > 3) { fprintf(stderr, "usage: kirabako-studio-templates <folder> [platformer|topdown|shmup|puzzle|garden3d]\n"); return 2; }
    int made = 0;
    for (size_t i = 0; i < sizeof TEMPLATES / sizeof TEMPLATES[0]; i++) {
        if (argc == 3 && strcmp(argv[2], TEMPLATES[i].id)) continue;
        char dir[1024];
        snprintf(dir, sizeof dir, "%s/%s", argv[1], TEMPLATES[i].folder);
        TEMPLATES[i].make(dir);
        printf("wrote %s\n", dir);
        made++;
    }
    if (!made) { fprintf(stderr, "kirabako-studio-templates: no template called %s\n", argv[2]); return 2; }
    return 0;
}

/* Kirabako Studio: export, check, pack and copy (see st_publish.h). */
#define _DEFAULT_SOURCE
#include "st_publish.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "kirabako/kirabako.h"
#include "kirabako/kb_platform.h"

static void set_err(char *err, int errlen, const char *fmt, const char *a) {
    if (err && errlen > 0) snprintf(err, (size_t)errlen, fmt, a);
}

static bool is_dir(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

/* removes a folder this Studio made: files and folders of files, never following links */
static void remove_tree(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode)) remove_tree(p);
        else remove(p);
    }
    closedir(d);
    rmdir(dir);
}

typedef struct { st_publish *r; } collect;
static void collect_problem(void *ud, kb_check_kind kind, const char *rel, const char *text) {
    st_publish *r = ((collect *)ud)->r;
    if (kind != KB_CHECK_PROBLEM && kind != KB_CHECK_WARNING) return;
    if (r->nlines >= ST_PUBLISH_LINES) return;
    snprintf(r->line[r->nlines++], sizeof r->line[0], "%s%s%s", rel, rel[0] ? ": " : "", text);
}

bool st_publish_game(const st_project *p, const char *src, const char *out_dir, st_publish *r, char *err, int errlen) {
    memset(r, 0, sizeof *r);
    if (!out_dir || !out_dir[0]) { set_err(err, errlen, "%s", "Choose a folder to export to"); return false; }
    if (!kb_platform_mkdirs(out_dir)) { set_err(err, errlen, "Cannot make the folder %s", out_dir); return false; }
    char slug[40];
    st_slug(p->name, "game", slug, sizeof slug);
    snprintf(r->folder, sizeof r->folder, "%s/%s", out_dir, slug);
    char kbx[1100];
    snprintf(kbx, sizeof kbx, "%s/%s.kbx", out_dir, slug);
    /* an earlier export is replaced (a sprite deleted since must not stay in it); anything else there is not ours */
    if (is_dir(r->folder)) {
        char man[1200];
        snprintf(man, sizeof man, "%s/manifest.json", r->folder);
        DIR *d = opendir(r->folder);
        bool empty = true;
        struct dirent *e;
        while (d && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) empty = false;
        if (d) closedir(d);
        if (!empty && !kb_platform_file_exists(man)) {
            set_err(err, errlen, "%s is a folder that is not an exported game; choose another place, or move it", r->folder);
            return false;
        }
        remove_tree(r->folder);
    }
    remove(kbx);
    if (!st_project_export(p, src, r->folder, false, r->notes, sizeof r->notes, err, errlen)) return false;
    collect c = { r };
    r->problems = kb_cart_check(r->folder, collect_problem, &c, &r->files);
    if (r->problems) return true;
    char perr[256];
    if (!kb_cart_pack(r->folder, kbx, perr, sizeof perr)) { set_err(err, errlen, "Could not make the .kbx: %s", perr); return false; }
    snprintf(r->kbx, sizeof r->kbx, "%s", kbx);
    return true;
}

/* ------------------------------------------------------------------ eject to code */
static const char EJECT_README[] =
"# %s: the code\n\n"
"This folder was made by Kirabako Studio's **Eject to code** from the project \"%s\". It is a normal Kirabako\n"
"cartridge: everything the game does is here, as Lua and plain files you can read, change and keep in git.\n"
"The Studio project it came from is unchanged; changes made here do not go back to it.\n\n"
"| File | What it is |\n"
"|---|---|\n"
"| `manifest.json` | The cartridge's name, ID, version and palette (the SDK guide's CARTRIDGES.md has every field). |\n"
"| `main.lua` | The Studio's game runtime: behaviours, events, dialogue, menus, the HUD, cutscenes, saving. Commented throughout. |\n"
"| `game.lua` | The project as data: maps, objects, sprites, sounds, dialogue, the HUD, cutscenes, particles. Hand-editable. |\n"
"| `events.lua` | The project's events, compiled to commented Lua: one function per event. |\n"
"| `scripts/` | The project's own scripts (objects' and tile flags'). |\n"
"| `sprites/`, `tilesets/` | Pictures (PNG) with their settings (JSON). |\n"
"| `sounds/`, `songs/` | Audio (WAV) and the piano-roll songs (JSON). |\n\n"
"## Play and change it\n\n"
"```sh\n"
"kirabako-run .            # play it (arrows, Z = A, X = B, Return = START)\n"
"kirabako-pack check .     # check it the way the console reads cartridges\n"
"kirabako-pack pack . ../%s.kbx   # one file, for a card or the simulator's Library\n"
"```\n\n"
"Start with `events.lua` and `scripts/`: they are your game's own code. `game.lua` is data (a big Lua table); "
"`main.lua` is the engine of a Studio game: change it when you want a game to work differently from what the "
"Studio offers. The console's API is in the SDK's docs/LUA_API.md; the Studio's `game.*` functions are described "
"in studio/README.md and next to each one in main.lua.\n";

bool st_publish_eject(const st_project *p, const char *src, const char *out_dir, st_publish *r, char *err, int errlen) {
    memset(r, 0, sizeof *r);
    if (!out_dir || !out_dir[0]) { set_err(err, errlen, "%s", "Choose a folder to eject to"); return false; }
    if (!kb_platform_mkdirs(out_dir)) { set_err(err, errlen, "Cannot make the folder %s", out_dir); return false; }
    char slug[40];
    st_slug(p->name, "game", slug, sizeof slug);
    snprintf(r->folder, sizeof r->folder, "%s/%s-code", out_dir, slug);
    if (is_dir(r->folder) || kb_platform_file_exists(r->folder)) {
        set_err(err, errlen, "%s is already there (code ejected before may have been changed): move it, or choose another folder", r->folder);
        return false;
    }
    if (!st_project_export(p, src, r->folder, false, r->notes, sizeof r->notes, err, errlen)) return false;
    char path[1200];
    snprintf(path, sizeof path, "%s/README.md", r->folder);
    FILE *f = fopen(path, "wb");
    if (!f) { set_err(err, errlen, "Cannot write %s", path); return false; }
    fprintf(f, EJECT_README, p->name, p->name, slug);
    if (fclose(f) != 0) { set_err(err, errlen, "Cannot write %s", path); return false; }
    collect c = { r };
    r->problems = kb_cart_check(r->folder, collect_problem, &c, &r->files);
    return true;
}

/* ------------------------------------------------------------------ where a .kbx can go */
static bool has_cartridges(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return false;
    struct dirent *e;
    bool found = false;
    while (!found && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        size_t n = strlen(e->d_name);
        if (n > 4 && !strcasecmp(e->d_name + n - 4, ".kbx")) found = true;
        else if (is_dir(p)) {
            char m[1500];
            snprintf(m, sizeof m, "%s/manifest.json", p);
            found = kb_platform_file_exists(m);
        }
    }
    closedir(d);
    return found;
}

static void add_volume(st_place *out, int max, int *n, const char *path, const char *name) {
    if (*n >= max) return;
    st_place *pl = &out[*n];
    char roms[1200], sys[1200], games[1200], own[1200];
    snprintf(roms, sizeof roms, "%s/roms", path);
    snprintf(sys, sizeof sys, "%s/system", path);
    snprintf(pl->name, sizeof pl->name, "%s", name);
    /* the card an RG CubeXX starts Kirabako from (platform/rg-cubexx/image): drive KIRABAKO, games in Games */
    snprintf(games, sizeof games, "%s/Games", path);
    snprintf(own, sizeof own, "%s/Kirabako", path);
    if (is_dir(games) && is_dir(own)) {
        pl->kind = ST_PLACE_CUBEXX;
        snprintf(pl->dest, sizeof pl->dest, "%.1090s", games);
    } else if (!strcasecmp(name, "SHARE") || (is_dir(roms) && is_dir(sys))) {
        pl->kind = ST_PLACE_CUBEXX;
        snprintf(pl->dest, sizeof pl->dest, "%s/kirabako", path);
    } else {
        pl->kind = ST_PLACE_CARD;
        if (has_cartridges(path)) snprintf(pl->dest, sizeof pl->dest, "%s", path);
        else snprintf(pl->dest, sizeof pl->dest, "%s/kirabako", path);
    }
    (*n)++;
}

#ifdef _WIN32
#define ST_DRIVES 26
#else
/* every folder in `parent` that is another file system than / (a mounted card or drive) */
static void scan_mounts(const char *parent, st_place *out, int max, int *n) {
    struct stat root, st;
    if (stat("/", &root) != 0) return;
    DIR *d = opendir(parent);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[1100];
        snprintf(p, sizeof p, "%s/%s", parent, e->d_name);
        struct stat ln;
        if (lstat(p, &ln) != 0 || S_ISLNK(ln.st_mode)) continue;   /* /Volumes/Macintosh HD is a link to / */
        if (stat(p, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_dev == root.st_dev) continue;
        add_volume(out, max, n, p, e->d_name);
    }
    closedir(d);
}

#endif

int st_places(st_place *out, int max) {
    int n = 0;
    const char *test = getenv("KIRABAKO_STUDIO_VOLUMES");
    if (test) {
        char list[4096];
        snprintf(list, sizeof list, "%s", test);
#ifdef _WIN32
#define BETWEEN ";"   /* a path has a ':' in it */
#else
#define BETWEEN ":"
#endif
        for (char *tok = strtok(list, BETWEEN); tok; tok = strtok(NULL, BETWEEN)) {
            const char *name = strrchr(tok, '/');
            if (is_dir(tok)) add_volume(out, max, &n, tok, name ? name + 1 : tok);
        }
    } else {
#if defined(_WIN32)
        char path[ST_DRIVES][8], label[ST_DRIVES][128];
        int nd = kb_win_drives(path, label, ST_DRIVES);
        for (int i = 0; i < nd; i++) {
            char shown[140];
            add_volume(out, max, &n, path[i], label[i]);
            if (n > 0 && strcmp(label[i], path[i])) {   /* "SHARE (E:)", as Explorer says it */
                snprintf(shown, sizeof shown, "%.110s (%s)", label[i], path[i]);
                snprintf(out[n - 1].name, sizeof out[n - 1].name, "%s", shown);
            }
        }
#elif defined(__APPLE__)
        scan_mounts("/Volumes", out, max, &n);
#else
        const char *user = getenv("USER");
        char dir[600];
        if (user && *user) {
            snprintf(dir, sizeof dir, "/media/%s", user);
            scan_mounts(dir, out, max, &n);
            snprintf(dir, sizeof dir, "/run/media/%s", user);
            scan_mounts(dir, out, max, &n);
        }
        scan_mounts("/media", out, max, &n);
#endif
    }
    char cfg[1000];
    if (n < max && kb_platform_config_dir(cfg, sizeof cfg)) {
        out[n].kind = ST_PLACE_LIBRARY;
        snprintf(out[n].name, sizeof out[n].name, "Simulator Library");
        snprintf(out[n].dest, sizeof out[n].dest, "%s/cartridges", cfg);
        n++;
    }
    return n;
}

bool st_copy_cartridge(const char *kbx, const st_place *to, char *out, int outlen, char *err, int errlen) {
    if (!kb_platform_mkdirs(to->dest)) { set_err(err, errlen, "Cannot make the folder %s (is the card locked or full?)", to->dest); return false; }
    const char *base = strrchr(kbx, '/');
    base = base ? base + 1 : kbx;
    char tmp[1300], dst[1300];
    snprintf(tmp, sizeof tmp, "%s/.%s.part", to->dest, base);
    snprintf(dst, sizeof dst, "%s/%s", to->dest, base);
    FILE *in = fopen(kbx, "rb");
    if (!in) { set_err(err, errlen, "Cannot read %s", kbx); return false; }
    FILE *o = fopen(tmp, "wb");
    if (!o) { fclose(in); set_err(err, errlen, "Cannot write to %s (is the card locked or full?)", to->dest); return false; }
    char buf[65536];
    size_t got;
    bool ok = true;
    while (ok && (got = fread(buf, 1, sizeof buf, in)) > 0) ok = fwrite(buf, 1, got, o) == got;
    ok = ok && !ferror(in);
    fclose(in);
    ok = fflush(o) == 0 && ok;
    ok = fsync(fileno(o)) == 0 && ok;
    ok = fclose(o) == 0 && ok;
    if (!ok) { remove(tmp); set_err(err, errlen, "Writing to %s failed (is the card full?)", to->dest); return false; }
    remove(dst);   /* (FAT and exFAT cards cannot rename over a file) */
    if (rename(tmp, dst) != 0) { remove(tmp); set_err(err, errlen, "Cannot name the file in %s", to->dest); return false; }
    /* read back the way the console will */
    char cerr[256];
    kb_cart_result res;
    kb_cart *c = kb_cart_open(dst, &res, cerr, sizeof cerr);
    if (!c) { if (err && errlen > 0) snprintf(err, (size_t)errlen, "The copy on %s cannot be read back: %s", to->name, cerr); return false; }
    kb_cart_close(c);
    if (out && outlen > 0) snprintf(out, (size_t)outlen, "%s", dst);
    return true;
}

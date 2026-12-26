/* kirabako-pack — check and pack cartridges.
 *   kirabako-pack check PATH          validate a cartridge folder or .kbx and every asset in it
 *   kirabako-pack pack FOLDER [OUT]   check, then write OUT (default FOLDER.kbx)
 *   kirabako-pack unpack FILE [FOLDER] the files of a .kbx as a folder again (default FILE without .kbx)
 *   kirabako-pack info PATH           print the manifest */
#define _DEFAULT_SOURCE
#include "kirabako/kb_platform.h"
#include "kirabako/kirabako.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* prints each finding of kb_cart_check the way this tool always has */
static void print_finding(void *ud, kb_check_kind kind, const char *rel, const char *text) {
    (void)ud;
    switch (kind) {
    case KB_CHECK_OK: if (text[0]) printf("  ✓ %s (%s)\n", rel, text); else printf("  ✓ %s\n", rel); break;
    case KB_CHECK_OTHER: printf("  · %s (%s)\n", rel, text); break;
    case KB_CHECK_WARNING: printf("  ! %s\n", text); break;
    case KB_CHECK_PROBLEM: printf("  ✗ %s: %s\n", rel, text); break;
    }
}

static void print_info(const kb_cart_manifest *m) {
    printf("  name        %s\n  id          %s\n  version     %s\n  developer   %s\n  type        %s\n", m->name, m->id, m->version, m->developer, m->type);
    printf("  runtime     %s\n  entry       %s\n  engine      %s or newer\n", m->runtime == KB_CART_RT_LUA ? "lua" : "native", m->entry[0] ? m->entry : "-", m->engine);
    printf("  targets     %s\n  palette     %s\n  icon        %s\n", m->architectures, m->has_palette ? m->palette.name : "(console default)", m->icon[0] ? m->icon : "-");
    if (m->description[0]) printf("  about       %s\n", m->description);
}

static int check(const char *path, bool quiet_ok) {
    char err[256] = "";
    kb_cart_result r;
    kb_cart *c = kb_cart_open(path, &r, err, sizeof err);
    printf("%s\n", path);
    if (!c) { printf("  ✗ %s: %s\n", kb_cart_result_name(r), err); return 1; }
    print_info(kb_cart_info(c));
    kb_cart_close(c);
    int files = 0, problems = kb_cart_check(path, print_finding, NULL, &files);
    if (problems) printf("%d problem%s in %d file%s\n", problems, problems == 1 ? "" : "s", files, files == 1 ? "" : "s");
    else if (!quiet_ok) printf("OK: %d file%s checked\n", files, files == 1 ? "" : "s");
    return problems ? 1 : 0;
}

/* ---- unpack ---- */
/* The next name in a .kbx's directory (kb_cart.c has the format). Opening the cartridge has already checked the whole
 * directory; the names are checked again by kb_cart_read. */
static bool next_name(FILE *f, char name[KB_CART_MAX_PATH + 1]) {
    uint8_t b[12];
    if (fread(b, 1, 2, f) != 2) return false;
    size_t n = (size_t)b[0] | (size_t)b[1] << 8;
    if (n == 0 || n > KB_CART_MAX_PATH || fread(name, 1, n, f) != n) return false;
    name[n] = '\0';
    return fread(b, 1, 12, f) == 12;   /* where it is, its size and its checksum */
}

static bool empty_or_new(const char *path) {
    struct stat st;
    if (stat(path, &st) != 0) return true;
    DIR *d = opendir(path);
    if (!d) return false;
    bool empty = true;
    for (struct dirent *e; empty && (e = readdir(d));) empty = !strcmp(e->d_name, ".") || !strcmp(e->d_name, "..");
    closedir(d);
    return empty;
}

/* one file of the cartridge to `folder`; with folder NULL it is only read, which checks its checksum */
static bool unpack_file(kb_cart *c, const char *rel, const char *folder) {
    char err[256] = "", out[4096];
    uint8_t *data;
    size_t len;
    if (!kb_cart_read(c, rel, &data, &len, err, sizeof err)) { fprintf(stderr, "  ✗ %s\n", err); return false; }
    bool ok = true;
    if (folder) {
        struct stat st;
        ok = snprintf(out, sizeof out, "%s/%s", folder, rel) < (int)sizeof out;
        char *slash = ok ? strrchr(out, '/') : NULL;
        if (slash) { *slash = '\0'; ok = kb_platform_mkdirs(out); *slash = '/'; }
        if (ok && stat(out, &st) == 0) {
            fprintf(stderr, "  ✗ %s: another file here has the same name apart from capital letters\n", rel);
            free(data);
            return false;
        }
        FILE *f = ok ? fopen(out, "wb") : NULL;
        ok = f && fwrite(data, 1, len, f) == len;
        if (f && fclose(f) != 0) ok = false;
        if (!ok) fprintf(stderr, "  ✗ cannot write %s/%s\n", folder, rel);
    }
    free(data);
    return ok;
}

static int unpack(const char *kbx, const char *given) {
    char err[256] = "", folder[4096];
    kb_cart_result r;
    kb_cart *c = kb_cart_open(kbx, &r, err, sizeof err);
    if (!c) { fprintf(stderr, "%s: %s: %s\n", kbx, kb_cart_result_name(r), err); return 1; }
    if (!kb_cart_is_archive(c)) { fprintf(stderr, "%s is a folder already; unpack takes a .kbx file\n", kbx); kb_cart_close(c); return 1; }
    int w = given ? snprintf(folder, sizeof folder, "%s", given) : snprintf(folder, sizeof folder, "%.*s", (int)strlen(kbx) - 4, kbx);
    if (w < 0 || w >= (int)sizeof folder) { fprintf(stderr, "that path is too long\n"); kb_cart_close(c); return 1; }
    if (!empty_or_new(folder)) {
        fprintf(stderr, "%s already exists and is not an empty folder; name another: kirabako-pack unpack %s FOLDER\n", folder, kbx);
        kb_cart_close(c);
        return 1;
    }
    FILE *f = fopen(kbx, "rb");
    uint8_t h[12];
    int files = 0;
    bool ok = f && fread(h, 1, 12, f) == 12;
    uint32_t n = ok ? (uint32_t)h[4] | (uint32_t)h[5] << 8 | (uint32_t)h[6] << 16 | (uint32_t)h[7] << 24 : 0;
    /* everything is read once before anything is written, so a damaged file leaves nothing half unpacked */
    for (int pass = 0; ok && pass < 2; pass++) {
        char name[KB_CART_MAX_PATH + 1];
        ok = fseek(f, 12, SEEK_SET) == 0;
        for (uint32_t i = 0; ok && i < n; i++) {
            ok = next_name(f, name) && unpack_file(c, name, pass ? folder : NULL);
            if (ok && pass) files++;
        }
        if (!ok && !pass) fprintf(stderr, "%s is damaged; nothing was unpacked\n", kbx);
        else if (!ok) fprintf(stderr, "stopped: only part of it is in %s\n", folder);
    }
    if (f) fclose(f);
    else fprintf(stderr, "cannot read %s\n", kbx);
    kb_cart_close(c);
    if (!ok) return 1;
    printf("unpacked %s (%d file%s)\n", folder, files, files == 1 ? "" : "s");
    return 0;
}

int main(int argc, char **argv) {
    kb_platform_args(&argc, &argv);
    kb_engine_init();
    kb_log_set_stderr(false);
    if (argc >= 3 && !strcmp(argv[1], "check")) return check(argv[2], false);
    if (argc >= 3 && !strcmp(argv[1], "info")) {
        char err[256];
        kb_cart_result r;
        kb_cart *c = kb_cart_open(argv[2], &r, err, sizeof err);
        if (!c) { fprintf(stderr, "%s: %s\n", kb_cart_result_name(r), err); return 1; }
        print_info(kb_cart_info(c));
        kb_cart_close(c);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "pack")) {
        if (check(argv[2], true)) { fprintf(stderr, "not packed: fix the problems above first\n"); return 1; }
        char out[4096];
        if (argc >= 4) snprintf(out, sizeof out, "%s", argv[3]);
        else {
            snprintf(out, sizeof out, "%s", argv[2]);
            size_t n = strlen(out);
            while (n > 1 && out[n - 1] == '/') out[--n] = '\0';
            strncat(out, ".kbx", sizeof out - strlen(out) - 1);
        }
        char err[256];
        if (!kb_cart_pack(argv[2], out, err, sizeof err)) { fprintf(stderr, "pack failed: %s\n", err); return 1; }
        struct stat st;
        stat(out, &st);
        printf("wrote %s (%lld bytes)\n", out, (long long)st.st_size);
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "unpack")) return unpack(argv[2], argc >= 4 ? argv[3] : NULL);
    if (argc > 1 && strcmp(argv[1], "--help") && strcmp(argv[1], "-h")) {
        bool known = !strcmp(argv[1], "check") || !strcmp(argv[1], "pack") || !strcmp(argv[1], "unpack") || !strcmp(argv[1], "info");
        if (known) fprintf(stderr, "kirabako-pack: %s what? it needs a path\n", argv[1]);
        else fprintf(stderr, "kirabako-pack: no command called \"%s\"\n", argv[1]);
        printf("\n");
    }
    printf("kirabako-pack %s — Kirabako cartridge tool\n"
           "  kirabako-pack check PATH           validate a cartridge (folder or .kbx) and its assets\n"
           "  kirabako-pack pack FOLDER [OUT]    check, then write a .kbx archive\n"
           "  kirabako-pack unpack FILE [FOLDER] the files of a .kbx as a folder again (default: FILE without .kbx)\n"
           "  kirabako-pack info PATH            show the manifest\n", KB_VERSION_STRING);
    return argc == 1 || !strcmp(argv[1], "--help") || !strcmp(argv[1], "-h") ? 0 : 2;
}

/* Kirabako Studio: standalone games (see st_standalone.h). */
#define _DEFAULT_SOURCE
#include "st_standalone.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#ifndef _WIN32
#include <spawn.h>
#include <sys/wait.h>
#endif
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "kirabako/kirabako.h"
#include "kirabako/kb_image.h"
#include "kirabako/kb_platform.h"

#include "kbs_winicon.h"   /* made by CMake: KBS_WINICON, platform/windows/kirabako.ico */

#ifndef _WIN32
extern char **environ;
#endif

#define MARKER ".kirabako-standalone"   /* in every folder made here, so a later one may replace it */

static bool fail(char *err, int errlen, const char *fmt, ...) {
    if (err && errlen > 0) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err, (size_t)errlen, fmt, ap);
        va_end(ap);
    }
    return false;
}

static bool is_dir(const char *p) {
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static bool exists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

/* a + b + c into out (cut short if it does not fit: paths here are far shorter) */
static void cat3(char *out, size_t cap, const char *a, const char *b, const char *c) {
    size_t o = 0;
    const char *parts[3] = { a, b, c };
    for (int i = 0; i < 3; i++)
        for (const char *s = parts[i]; *s && o + 1 < cap; s++) out[o++] = *s;
    if (cap) out[o < cap ? o : cap - 1] = 0;
}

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

static uint8_t *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *buf = NULL;
    size_t n = 0, cap = 0;
    for (;;) {
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 65536;
            uint8_t *nb = realloc(buf, nc);
            if (!nb) { free(buf); fclose(f); return NULL; }
            buf = nb;
            cap = nc;
        }
        size_t got = fread(buf + n, 1, cap - n, f);
        n += got;
        if (got == 0) break;
    }
    bool bad = ferror(f) != 0;
    fclose(f);
    if (bad) { free(buf); return NULL; }
    *len = n;
    return buf;
}

static bool write_file(const char *path, const void *data, size_t len, mode_t mode) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, len, f) == len;
    ok = fclose(f) == 0 && ok;
    if (ok) chmod(path, mode);
    else remove(path);
    return ok;
}

static bool copy_file(const char *src, const char *dst, mode_t mode) {
    size_t n = 0;
    uint8_t *d = read_file(src, &n);
    if (!d) return false;
    bool ok = write_file(dst, d, n, mode);
    free(d);
    return ok;
}

static bool write_text(const char *path, const char *text) { return write_file(path, text, strlen(text), 0644); }

/* <out>/<name>: made empty for a new one. An earlier one made here is replaced; anything else is left alone. */
static bool fresh_folder(const char *out_dir, const char *name, char *folder, size_t cap, char *err, int errlen) {
    if (!out_dir || !out_dir[0]) return fail(err, errlen, "Choose a folder to export to");
    snprintf(folder, cap, "%s/%s", out_dir, name);
    if (is_dir(folder)) {
        char m[1300];
        snprintf(m, sizeof m, "%s/" MARKER, folder);
        DIR *d = opendir(folder);
        bool empty = true;
        struct dirent *e;
        while (d && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) empty = false;
        if (d) closedir(d);
        if (!empty && !exists(m)) return fail(err, errlen, "%s is a folder Kirabako Studio did not make; move it, or choose another export folder", folder);
        remove_tree(folder);
    } else if (exists(folder)) return fail(err, errlen, "%s is a file; move it, or choose another export folder", folder);
    if (!kb_platform_mkdirs(folder)) return fail(err, errlen, "Cannot make the folder %s", folder);
    char m[1300];
    snprintf(m, sizeof m, "%s/" MARKER, folder);
    if (!write_text(m, "Made by Kirabako Studio. The Studio replaces this folder when it makes it again.\n"))
        return fail(err, errlen, "Cannot write in %s", folder);
    return true;
}

static bool check_kbx(const char *kbx, char *err, int errlen) {
    if (!kbx || !kbx[0] || !exists(kbx)) return fail(err, errlen, "Export the game first: this needs its .kbx");
    char cerr[256];
    kb_cart_result res;
    kb_cart *c = kb_cart_open(kbx, &res, cerr, sizeof cerr);
    if (!c) return fail(err, errlen, "%s cannot be read: %s", kbx, cerr);
    kb_cart_close(c);
    return true;
}

/* ------------------------------------------------------------------ what a program is */
static uint32_t rd32le(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
static uint32_t rd32be(const uint8_t *b) { return (uint32_t)b[3] | (uint32_t)b[2] << 8 | (uint32_t)b[1] << 16 | (uint32_t)b[0] << 24; }

bool st_binary_kind(const char *path, char *kind, int cap) {
    if (kind && cap > 0) kind[0] = 0;
    FILE *f = path ? fopen(path, "rb") : NULL;
    if (!f) return false;
    uint8_t h[64] = { 0 };
    size_t n = fread(h, 1, sizeof h, f);
    fclose(f);
    const char *k = NULL;
    if (n >= 20 && h[0] == 0x7f && h[1] == 'E' && h[2] == 'L' && h[3] == 'F' && h[5] == 1) {   /* ELF, little-endian */
        unsigned type = (unsigned)h[16] | (unsigned)h[17] << 8, machine = (unsigned)h[18] | (unsigned)h[19] << 8;
        if (type == 2 || type == 3) {   /* an executable (or a position-independent one) */
            if (h[4] == 2 && machine == 0xB7) k = "linux-arm64";
            else if (h[4] == 2 && machine == 0x3E) k = "linux-x86_64";
            else if (h[4] == 1 && machine == 0x28) k = "linux-armhf";
            else if (h[4] == 1 && machine == 0x03) k = "linux-x86";
        }
    } else if (n >= 8 && rd32le(h) == 0xFEEDFACFu) {   /* 64-bit Mach-O */
        uint32_t cpu = rd32le(h + 4);
        if (cpu == 0x0100000Cu) k = "macos-arm64";
        else if (cpu == 0x01000007u) k = "macos-x86_64";
    } else if (n >= 8 && rd32be(h) == 0xCAFEBABEu && rd32be(h + 4) >= 1 && rd32be(h + 4) <= 8) {   /* universal */
        k = "macos-universal";
    }
    else if (n >= 64 && h[0] == 'M' && h[1] == 'Z') {   /* Windows: the real header is further on */
        uint8_t w[24] = { 0 };
        f = fopen(path, "rb");
        bool got = f && fseek(f, (long)(rd32le(h + 60) & 0xffffff), SEEK_SET) == 0 && fread(w, 1, sizeof w, f) == sizeof w;
        if (f) fclose(f);
        unsigned machine = (unsigned)w[4] | (unsigned)w[5] << 8, flags = (unsigned)w[22] | (unsigned)w[23] << 8;
        if (got && !memcmp(w, "PE\0\0", 4) && machine == 0x8664 && (flags & 0x0002) && !(flags & 0x2000)) k = "windows-x86_64";   /* a program, not a DLL */
    }
    if (!k) return false;
    if (kind && cap > 0) snprintf(kind, (size_t)cap, "%s", k);
    return true;
}

static bool is_mac_kind(const char *k) { return !strncmp(k, "macos-", 6); }
static bool is_linux_kind(const char *k) { return !strncmp(k, "linux-", 6); }
static bool is_windows_kind(const char *k) { return !strncmp(k, "windows-", 8); }

static int name_cmp(const void *a, const void *b) { return strcmp(((const st_player *)a)->path, ((const st_player *)b)->path); }

int st_players(const char *own, const char *players_dir, st_player *out, int max) {
    int n = 0;
    if (own && own[0] && n < max && st_binary_kind(own, out[n].kind, sizeof out[n].kind)) {
        snprintf(out[n].path, sizeof out[n].path, "%s", own);
        out[n].own = true;
        n++;
    }
    int first = n;
    DIR *d = players_dir && players_dir[0] ? opendir(players_dir) : NULL;
    struct dirent *e;
    while (d && n < max && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        st_player pl = { .own = false };
        snprintf(pl.path, sizeof pl.path, "%s/%s", players_dir, e->d_name);
        if (is_dir(pl.path) || !st_binary_kind(pl.path, pl.kind, sizeof pl.kind)) continue;
        out[n++] = pl;
    }
    if (d) closedir(d);
    qsort(out + first, (size_t)(n - first), sizeof *out, name_cmp);
    /* one of each kind: the first one wins */
    int m = 0;
    for (int i = 0; i < n; i++) {
        bool dup = false;
        for (int j = 0; j < m; j++) if (!strcmp(out[j].kind, out[i].kind)) dup = true;
        if (!dup) out[m++] = out[i];
    }
    return m;
}

/* ------------------------------------------------------------------ names and words */
/* the game's name as a file name (no '/' or ':', not starting with '.') */
static void file_name(const char *name, char *out, size_t cap, bool windows) {
    size_t o = 0;
    for (const char *s = name; *s && o + 1 < cap; s++) {
        char c = *s;
        if (c == '/' || c == ':' || c == '\\' || (unsigned char)c < 32) c = '-';
        if (windows && strchr("<>\"|?*", c)) c = '-';
        if (o == 0 && (c == '.' || c == ' ')) continue;
        out[o++] = c;
    }
    while (o > 0 && (out[o - 1] == ' ' || out[o - 1] == '.')) o--;
    out[o] = 0;
    if (!o) snprintf(out, cap, "Game");
    static const char *const TAKEN[] = { "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "lpt1", "lpt2", "lpt3" };
    for (size_t i = 0; windows && i < sizeof TAKEN / sizeof *TAKEN; i++)   /* Windows keeps these for devices */
        if (!strcasecmp(out, TAKEN[i]) && o + 6 < cap) memcpy(out + o, " game", 6);
}

static void xml_escape(const char *s, char *out, size_t cap) {
    size_t o = 0;
    for (; *s && o + 7 < cap; s++) {
        const char *r = NULL;
        switch (*s) {
        case '&': r = "&amp;"; break;
        case '<': r = "&lt;"; break;
        case '>': r = "&gt;"; break;
        case '"': r = "&quot;"; break;
        case '\'': r = "&apos;"; break;
        default: break;
        }
        if (r) { size_t l = strlen(r); memcpy(out + o, r, l); o += l; }
        else if ((unsigned char)*s >= 32) out[o++] = *s;
    }
    out[o] = 0;
}

/* a bundle identifier: letters, digits, '-' and '.' */
static void bundle_id(const st_project *p, const char *slug, char *out, size_t cap) {
    size_t o = 0;
    for (const char *s = p->id; *s && o + 1 < cap; s++) {
        char c = *s;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.';
        out[o++] = ok ? c : '-';
    }
    out[o] = 0;
    if (!o || out[0] == '.') snprintf(out, cap, "studio.%s", slug);
}

/* "1.2.0" from "1.2.0 beta": the digits and dots at the start (macOS wants only those), or 1.0.0 */
static void bundle_version(const char *v, char *out, size_t cap) {
    size_t o = 0;
    while (*v == ' ' || *v == 'v' || *v == 'V') v++;
    for (; *v && o + 1 < cap && ((*v >= '0' && *v <= '9') || *v == '.'); v++) out[o++] = *v;
    while (o > 0 && out[o - 1] == '.') o--;
    out[o] = 0;
    if (!o) snprintf(out, cap, "1.0.0");
}

static const char *kind_words(const char *k) {
    if (!strcmp(k, "macos-arm64")) return "Macs with Apple silicon (M1 and later)";
    if (!strcmp(k, "macos-x86_64")) return "Macs with an Intel processor";
    if (!strcmp(k, "macos-universal")) return "any Mac (Apple silicon or Intel)";
    if (!strcmp(k, "linux-arm64")) return "64-bit ARM Linux (a Raspberry Pi with the 64-bit Raspberry Pi OS, a ClockworkPi uConsole, ...)";
    if (!strcmp(k, "linux-armhf")) return "32-bit ARM Linux (a Raspberry Pi with the 32-bit Raspberry Pi OS, ...)";
    if (!strcmp(k, "linux-x86_64")) return "64-bit PC Linux (Ubuntu, Debian, Fedora, SteamOS desktop mode, ...)";
    if (!strcmp(k, "linux-x86")) return "32-bit PC Linux";
    if (!strcmp(k, "windows-x86_64")) return "Windows 10 and 11 (64-bit PCs)";
    return k;
}

static const char CONTROLS[] =
    "Keyboard: arrow keys to move, Z = A, X = B, C = C, A = L, S = R, Return = START, right Shift = SELECT.\n"
    "A game controller works too. F11 (or Alt+Return) switches full screen on and off.\n"
    "To stop: close the window, or hold START and SELECT for a second.\n";

static void about_game(const st_project *p, char *out, size_t cap) {
    snprintf(out, cap, "%s%s%s%s%s%s%s\n", p->name[0] ? p->name : "A game",
             p->version[0] ? " " : "", p->version,
             p->developer[0] ? ", by " : "", p->developer,
             p->description[0] ? "\n" : "", p->description);
}

/* ------------------------------------------------------------------ the Mac app's icon */
static void put32be(uint8_t *b, uint32_t v) { b[0] = (uint8_t)(v >> 24); b[1] = (uint8_t)(v >> 16); b[2] = (uint8_t)(v >> 8); b[3] = (uint8_t)v; }

uint8_t *st_icns_from_icon(const uint8_t icon[ST_ICON * ST_ICON], const uint32_t pal[5], size_t *len) {
    static const struct { const char *type; int size; } SIZES[] = { { "ic07", 128 }, { "ic08", 256 }, { "ic09", 512 }, { "ic10", 1024 } };
    uint32_t p6[6] = { pal[0], pal[1], pal[2], pal[3], pal[4], 0 };
    uint8_t *png[4] = { NULL };
    size_t plen[4] = { 0 }, total = 8;
    bool ok = true;
    for (int s = 0; s < 4 && ok; s++) {
        int side = SIZES[s].size, scale = side * 56 / 1024, off = (side - ST_ICON * scale) / 2;   /* macOS's margin */
        uint8_t *idx = malloc((size_t)side * (size_t)side);
        if (!idx) { ok = false; break; }
        memset(idx, 5, (size_t)side * (size_t)side);
        for (int y = 0; y < ST_ICON * scale; y++)
            for (int x = 0; x < ST_ICON * scale; x++) {
                uint8_t v = icon[(y / scale) * ST_ICON + x / scale];
                idx[(size_t)(y + off) * (size_t)side + (size_t)(x + off)] = v < 5 ? v : 5;
            }
        png[s] = kb_png_encode_indexed(idx, side, side, p6, 6, 5, &plen[s]);
        free(idx);
        if (!png[s]) ok = false;
        total += 8 + plen[s];
    }
    uint8_t *out = ok ? malloc(total) : NULL;
    if (out) {
        memcpy(out, "icns", 4);
        put32be(out + 4, (uint32_t)total);
        size_t o = 8;
        for (int s = 0; s < 4; s++) {
            memcpy(out + o, SIZES[s].type, 4);
            put32be(out + o + 4, (uint32_t)(8 + plen[s]));
            memcpy(out + o + 8, png[s], plen[s]);
            o += 8 + plen[s];
        }
        *len = total;
    }
    for (int s = 0; s < 4; s++) free(png[s]);
    return out;
}

static bool icon_pal(const st_project *p, uint32_t pal[5]) {
    if (!p->has_icon || p->npal <= 0) return false;
    int ip = p->icon_pal >= 0 && p->icon_pal < p->npal ? p->icon_pal : 0;
    memcpy(pal, p->pal[ip].c, 5 * sizeof *pal);
    return true;
}

/* ------------------------------------------------------------------ macOS's tools (on a Mac) */
/* runs a program (found on PATH) and keeps what it prints (both streams). The exit status, or -1. */
static int run_capture(char *const argv[], char *out, size_t cap) {
    if (cap) out[0] = 0;
#ifdef _WIN32
    (void)argv;
    return -1;   /* only a Mac has these tools */
#else
    int fd[2];
    if (pipe(fd) != 0) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 1);
    posix_spawn_file_actions_adddup2(&fa, fd[1], 2);
    posix_spawn_file_actions_addclose(&fa, fd[0]);
    posix_spawn_file_actions_addclose(&fa, fd[1]);
    pid_t pid;
    int rc = posix_spawnp(&pid, argv[0], &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    if (rc != 0) { close(fd[0]); return -1; }
    size_t n = 0;
    char buf[4096];
    ssize_t got;
    while ((got = read(fd[0], buf, sizeof buf)) > 0 || (got < 0 && errno == EINTR)) {
        if (got <= 0) continue;
        size_t take = cap > n + 1 ? cap - n - 1 : 0;
        if ((size_t)got < take) take = (size_t)got;
        memcpy(out + n, buf, take);
        n += take;
    }
    if (cap) out[n] = 0;
    close(fd[0]);
    int st;
    while (waitpid(pid, &st, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
#endif
}

int st_otool_deps(const char *text, char out[][1100], int max) {
    int n = 0;
    const char *s = text;
    while (s && *s) {
        const char *e = strchr(s, '\n');
        size_t len = e ? (size_t)(e - s) : strlen(s);
        char line[1300];
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, s, len);
        line[len] = 0;
        s = e ? e + 1 : NULL;
        if (line[0] != '\t' && line[0] != ' ') continue;   /* "file:" and "file (architecture x):" lines */
        char *p = line;
        while (*p == '\t' || *p == ' ') p++;
        char *paren = strstr(p, " (");
        if (paren) *paren = 0;
        if (!*p || !strncmp(p, "/usr/lib/", 9) || !strncmp(p, "/System/", 8)) continue;
        bool dup = false;
        for (int i = 0; i < n; i++) if (!strcmp(out[i], p)) dup = true;
        if (dup || n >= max) continue;
        cat3(out[n++], 1100, p, "", "");
    }
    return n;
}

int st_otool_rpaths(const char *text, char out[][1100], int max) {
    int n = 0;
    bool in_rpath = false;
    const char *s = text;
    while (s && *s) {
        const char *e = strchr(s, '\n');
        size_t len = e ? (size_t)(e - s) : strlen(s);
        char line[1300];
        if (len >= sizeof line) len = sizeof line - 1;
        memcpy(line, s, len);
        line[len] = 0;
        s = e ? e + 1 : NULL;
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!strncmp(p, "cmd ", 4)) { in_rpath = strstr(p, "LC_RPATH") != NULL; continue; }
        if (in_rpath && !strncmp(p, "path ", 5)) {
            p += 5;
            char *off = strstr(p, " (offset");
            if (off) *off = 0;
            if (n < max) snprintf(out[n++], 1100, "%s", p);
            in_rpath = false;
        }
    }
    return n;
}

static void dir_of(const char *path, char *out, size_t cap) {
    snprintf(out, cap, "%s", path);
    char *sl = strrchr(out, '/');
    if (sl && sl != out) *sl = 0;
    else snprintf(out, cap, "%s", sl ? "/" : ".");
}

static const char *base_of(const char *path) {
    const char *b = strrchr(path, '/');
    return b ? b + 1 : path;
}

/* "@loader_path/x" etc. made into a real path; false if it names nothing that exists */
static bool resolve_dep(const char *dep, const char *loader_dir, const char *exe_dir, char rpaths[][1100], int nr,
                        char *out, size_t cap) {
    if (!strncmp(dep, "@rpath/", 7)) {
        for (int i = 0; i < nr; i++) {
            char rp[1100];
            if (!strncmp(rpaths[i], "@loader_path", 12)) snprintf(rp, sizeof rp, "%s%s", loader_dir, rpaths[i] + 12);
            else if (!strncmp(rpaths[i], "@executable_path", 16)) snprintf(rp, sizeof rp, "%s%s", exe_dir, rpaths[i] + 16);
            else snprintf(rp, sizeof rp, "%s", rpaths[i]);
            cat3(out, cap, rp, "/", dep + 7);
            if (exists(out)) return true;
        }
        return false;
    }
    if (!strncmp(dep, "@loader_path/", 13)) cat3(out, cap, loader_dir, "/", dep + 13);
    else if (!strncmp(dep, "@executable_path/", 17)) cat3(out, cap, exe_dir, "/", dep + 17);
    else snprintf(out, cap, "%s", dep);
    return exists(out);
}

#define MAX_LIBS 24
#define TOOL_OUT 65536

/* Puts the libraries the program needs (and the ones they need) in Contents/Frameworks, points the program and
 * them there, and signs it all ad hoc. Says what it did, or what went wrong, in `notes`. */
static bool mac_fixup(const char *app, const char *exe, const char *player, char *notes, size_t ncap) {
    char fw[1300];
    snprintf(fw, sizeof fw, "%s/Contents/Frameworks", app);
    char *text = malloc(TOOL_OUT);
    char (*deps)[1100] = malloc(sizeof(char[64][1100]));
    char (*rps)[1100] = malloc(sizeof(char[16][1100]));
    struct { char at[1300]; char origin_dir[1100]; } *libs = malloc(sizeof *libs * (MAX_LIBS + 1));
    if (!text || !deps || !rps || !libs) { free(text); free(deps); free(rps); free(libs); snprintf(notes, ncap, "Out of memory."); return false; }
    char exe_origin[1100];
    dir_of(player, exe_origin, sizeof exe_origin);
    int nlibs = 0, ncopied = 0;
    cat3(libs[0].at, sizeof libs[0].at, exe, "", "");
    snprintf(libs[0].origin_dir, sizeof libs[0].origin_dir, "%s", exe_origin);
    int total = 1;
    bool ok = true;
    char problem[600] = "";
    for (int i = 0; i < total && ok; i++) {
        char *argL[] = { "otool", "-L", libs[i].at, NULL };
        if (run_capture(argL, text, TOOL_OUT) != 0) {
            snprintf(problem, sizeof problem, "otool could not read %s (are the Xcode command line tools installed? xcode-select --install)", base_of(libs[i].at));
            ok = false;
            break;
        }
        int nd = st_otool_deps(text, deps, 64);
        char *argl[] = { "otool", "-l", libs[i].at, NULL };
        int nr = run_capture(argl, text, TOOL_OUT) == 0 ? st_otool_rpaths(text, rps, 16) : 0;
        for (int d = 0; d < nd && ok; d++) {
            const char *base = base_of(deps[d]);
            if (i > 0 && !strcmp(base, base_of(libs[i].at))) continue;   /* a library's own name */
            char real[1100], inside[1300];
            cat3(inside, sizeof inside, fw, "/", base);
            if (!exists(inside)) {
                if (!resolve_dep(deps[d], libs[i].origin_dir, exe_origin, rps, nr, real, sizeof real)) {
                    snprintf(problem, sizeof problem, "%s needs %s, which is not on this Mac", base_of(libs[i].at), deps[d]);
                    ok = false;
                    break;
                }
                if (total > MAX_LIBS) { snprintf(problem, sizeof problem, "more than %d libraries", MAX_LIBS); ok = false; break; }
                char rp[PATH_MAX];
                if (!kb_platform_mkdirs(fw) || !copy_file(realpath(real, rp) ? rp : real, inside, 0755)) {
                    cat3(problem, sizeof problem, "cannot copy ", real, " into the app");
                    ok = false;
                    break;
                }
                snprintf(libs[total].at, sizeof libs[total].at, "%s", inside);
                dir_of(real, libs[total].origin_dir, sizeof libs[total].origin_dir);
                total++;
                ncopied++;
            }
            char newname[1200];
            snprintf(newname, sizeof newname, "@executable_path/../Frameworks/%s", base);
            char *argc_[] = { "install_name_tool", "-change", deps[d], newname, libs[i].at, NULL };
            if (run_capture(argc_, text, TOOL_OUT) != 0) {
                snprintf(problem, sizeof problem, "install_name_tool failed on %s: %.300s", base_of(libs[i].at), text);
                ok = false;
            }
        }
        if (ok && i > 0) {
            char idname[1200];
            snprintf(idname, sizeof idname, "@executable_path/../Frameworks/%s", base_of(libs[i].at));
            char *argid[] = { "install_name_tool", "-id", idname, libs[i].at, NULL };
            if (run_capture(argid, text, TOOL_OUT) != 0) {
                snprintf(problem, sizeof problem, "install_name_tool failed on %s: %.300s", base_of(libs[i].at), text);
                ok = false;
            }
        }
    }
    nlibs = total - 1;
    /* sign: the libraries first, then the app (which signs its program) */
    bool signed_ok = ok;
    for (int i = 1; i < total && signed_ok; i++) {
        char *args[] = { "codesign", "--force", "--sign", "-", libs[i].at, NULL };
        if (run_capture(args, text, TOOL_OUT) != 0) signed_ok = false;
    }
    if (signed_ok) {
        char *args[] = { "codesign", "--force", "--sign", "-", (char *)app, NULL };
        if (run_capture(args, text, TOOL_OUT) != 0) signed_ok = false;
    }
    if (!ok) snprintf(notes, ncap, "The app may only work on this Mac: %s.", problem);
    else if (!signed_ok) snprintf(notes, ncap, "%d librar%s put inside, but signing failed: %.300s", nlibs, nlibs == 1 ? "y" : "ies", text);
    else snprintf(notes, ncap, "%d librar%s put inside (%s); signed ad hoc (not notarised).", ncopied, ncopied == 1 ? "y" : "ies",
                  ncopied ? "the app needs nothing installed" : "none were needed");
    free(text); free(deps); free(rps); free(libs);
    return ok && signed_ok;
}

static bool want_mac_tools(void) {
#ifdef __APPLE__
    return true;
#else
    const char *e = getenv("KIRABAKO_STUDIO_MAC_TOOLS");
    return e && !strcmp(e, "1");
#endif
}

/* ------------------------------------------------------------------ the three kinds */
bool st_make_mac_app(const st_project *p, const char *kbx, const char *player, const char *out_dir, st_standalone *r,
                     char *err, int errlen) {
    memset(r, 0, sizeof *r);
    if (!check_kbx(kbx, err, errlen)) return false;
    if (!st_binary_kind(player, r->kind, sizeof r->kind) || !is_mac_kind(r->kind))
        return fail(err, errlen, "%s is not a player for macOS", player ? player : "(none)");
    char slug[40], name[ST_NAME_MAX + 8], folder_name[80];
    st_slug(p->name, "game", slug, sizeof slug);
#ifdef _WIN32
    file_name(p->name, name, sizeof name, true);   /* this disk has Windows' rules */
#else
    file_name(p->name, name, sizeof name, false);
#endif
    snprintf(folder_name, sizeof folder_name, "%s-%s", slug, r->kind);
    if (!fresh_folder(out_dir, folder_name, r->folder, sizeof r->folder, err, errlen)) return false;
    { char nm[ST_NAME_MAX + 16]; cat3(nm, sizeof nm, "/", name, ".app"); cat3(r->main, sizeof r->main, r->folder, nm, ""); }
    char macos[1300], res[1300], path[1400];
    snprintf(macos, sizeof macos, "%s/Contents/MacOS", r->main);
    snprintf(res, sizeof res, "%s/Contents/Resources", r->main);
    if (!kb_platform_mkdirs(macos) || !kb_platform_mkdirs(res)) return fail(err, errlen, "Cannot make %s", r->main);
    char exe[1400];
    snprintf(exe, sizeof exe, "%s/%s", macos, slug);
    if (!copy_file(player, exe, 0755)) return fail(err, errlen, "Cannot copy the player %s", player);
    snprintf(path, sizeof path, "%s/game.kbx", res);
    if (!copy_file(kbx, path, 0644)) return fail(err, errlen, "Cannot copy %s", kbx);
    uint32_t pal[5];
    bool icon = icon_pal(p, pal);
    if (icon) {
        size_t n = 0;
        uint8_t *icns = st_icns_from_icon(p->icon, pal, &n);
        snprintf(path, sizeof path, "%s/icon.icns", res);
        bool w = icns && write_file(path, icns, n, 0644);
        free(icns);
        if (!w) return fail(err, errlen, "Cannot write the app's icon");
    }
    char xname[ST_NAME_MAX * 6 + 8], xid[400], xver[64], xdev[ST_NAME_MAX * 6 + 8], id[100], ver[32];
    xml_escape(name, xname, sizeof xname);
    bundle_id(p, slug, id, sizeof id);
    xml_escape(id, xid, sizeof xid);
    bundle_version(p->version, ver, sizeof ver);
    xml_escape(ver, xver, sizeof xver);
    xml_escape(p->developer, xdev, sizeof xdev);
    char plist[4096];
    snprintf(plist, sizeof plist,
             "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
             "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
             "<plist version=\"1.0\">\n<dict>\n"
             "  <key>CFBundleDevelopmentRegion</key><string>en</string>\n"
             "  <key>CFBundleExecutable</key><string>%s</string>\n"
             "  <key>CFBundleIdentifier</key><string>%s</string>\n"
             "  <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>\n"
             "  <key>CFBundleName</key><string>%s</string>\n"
             "  <key>CFBundleDisplayName</key><string>%s</string>\n"
             "  <key>CFBundlePackageType</key><string>APPL</string>\n"
             "  <key>CFBundleShortVersionString</key><string>%s</string>\n"
             "  <key>CFBundleVersion</key><string>%s</string>\n"
             "%s"
             "  <key>LSApplicationCategoryType</key><string>public.app-category.games</string>\n"
             "  <key>LSMinimumSystemVersion</key><string>11.0</string>\n"
             "  <key>NSHighResolutionCapable</key><true/>\n"
             "  <key>NSHumanReadableCopyright</key><string>%s</string>\n"
             "</dict>\n</plist>\n",
             slug, xid, xname, xname, xver, xver, icon ? "  <key>CFBundleIconFile</key><string>icon</string>\n" : "", xdev);
    snprintf(path, sizeof path, "%s/Contents/Info.plist", r->main);
    if (!write_text(path, plist)) return fail(err, errlen, "Cannot write %s", path);
    snprintf(path, sizeof path, "%s/Contents/PkgInfo", r->main);
    if (!write_text(path, "APPL????")) return fail(err, errlen, "Cannot write %s", path);

    if (want_mac_tools()) mac_fixup(r->main, exe, player, r->notes, sizeof r->notes);
    else snprintf(r->notes, sizeof r->notes, "Made away from a Mac: the libraries the player needs (SDL2) are not inside and "
                                             "it is not signed. Make it on a Mac to share it.");

    char about[ST_NAME_MAX * 3 + ST_DESC_MAX + 64], readme[4096];
    about_game(p, about, sizeof about);
    snprintf(readme, sizeof readme,
             "%s\n"
             "Made with Kirabako Studio, for %s.\n\n"
             "Double-click \"%s\" to play. You can put it in Applications.\n\n"
             "The first time, macOS may say it cannot check the app, because it is not signed by a registered Apple\n"
             "developer. Then: Control-click (or right-click) the app, choose Open, and Open again. On macOS 15 or later,\n"
             "try to open it once, then go to System Settings > Privacy & Security and choose Open Anyway.\n\n"
             "%s\n"
             "Saved games are kept in your user folder, under Library/Application Support/Kirabako/saves.\n",
             about, kind_words(r->kind), name, CONTROLS);
    snprintf(path, sizeof path, "%s/READ ME.txt", r->folder);
    if (!write_text(path, readme)) return fail(err, errlen, "Cannot write %s", path);
    return true;
}

bool st_make_linux(const st_project *p, const char *kbx, const char *player, const char *out_dir, st_standalone *r,
                   char *err, int errlen) {
    memset(r, 0, sizeof *r);
    if (!check_kbx(kbx, err, errlen)) return false;
    if (!st_binary_kind(player, r->kind, sizeof r->kind) || !is_linux_kind(r->kind))
        return fail(err, errlen, "%s is not a player for Linux", player ? player : "(none)");
    char slug[40], folder_name[80], path[1300];
    st_slug(p->name, "game", slug, sizeof slug);
    snprintf(folder_name, sizeof folder_name, "%s-%s", slug, r->kind);
    if (!fresh_folder(out_dir, folder_name, r->folder, sizeof r->folder, err, errlen)) return false;
    cat3(r->main, sizeof r->main, r->folder, "/", slug);
    if (!copy_file(player, r->main, 0755)) return fail(err, errlen, "Cannot copy the player %s", player);
    snprintf(path, sizeof path, "%s/game.kbx", r->folder);
    if (!copy_file(kbx, path, 0644)) return fail(err, errlen, "Cannot copy %s", kbx);
    uint32_t pal[5];
    if (icon_pal(p, pal)) {   /* icon.png, 128 x 128, for a menu entry */
        enum { S = 8, SIDE = ST_ICON * S };
        uint8_t idx[SIDE * SIDE];
        for (int y = 0; y < SIDE; y++)
            for (int x = 0; x < SIDE; x++) {
                uint8_t v = p->icon[(y / S) * ST_ICON + x / S];
                idx[y * SIDE + x] = v < 5 ? v : 5;
            }
        uint32_t p6[6] = { pal[0], pal[1], pal[2], pal[3], pal[4], 0 };
        size_t n = 0;
        uint8_t *png = kb_png_encode_indexed(idx, SIDE, SIDE, p6, 6, 5, &n);
        snprintf(path, sizeof path, "%s/icon.png", r->folder);
        bool w = png && write_file(path, png, n, 0644);
        free(png);
        if (!w) return fail(err, errlen, "Cannot write the icon");
    }
    snprintf(r->notes, sizeof r->notes, "Needs SDL2 on the computer that runs it (most Linux desktops have it).");
    char about[ST_NAME_MAX * 3 + ST_DESC_MAX + 64], readme[4096];
    about_game(p, about, sizeof about);
    snprintf(readme, sizeof readme,
             "%s\n"
             "Made with Kirabako Studio, for %s.\n\n"
             "To play: double-click \"%s\" in this folder, or in a terminal here type   ./%s\n"
#ifdef _WIN32
             "(made on Windows: first tell Linux it is a program, once:   chmod +x \"%s\")\n"
#endif
             "(keep game.kbx next to it). If it does not start, it needs the SDL2 library:\n"
             "  Debian, Ubuntu, Raspberry Pi OS:  sudo apt install libsdl2-2.0-0\n"
             "  Fedora:                           sudo dnf install SDL2\n"
             "  Arch:                             sudo pacman -S sdl2\n\n"
             "%s\n"
             "Saved games are kept in ~/.local/share/kirabako/saves.\n",
             about, kind_words(r->kind), slug, slug,
#ifdef _WIN32
             slug,
#endif
             CONTROLS);
    snprintf(path, sizeof path, "%s/READ ME.txt", r->folder);
    if (!write_text(path, readme)) return fail(err, errlen, "Cannot write %s", path);
    return true;
}

/* ------------------------------------------------------------------ Windows */
static size_t find_bytes(const uint8_t *in, size_t n, const uint8_t *what, size_t len) {   /* n when it is not there */
    if (len == 0 || len > n) return n;
    const uint8_t *p = in, *end = in + (n - len) + 1;
    while (p < end && (p = memchr(p, what[0], (size_t)(end - p)))) {
        if (!memcmp(p, what, len)) return (size_t)(p - in);
        p++;
    }
    return n;
}

int st_windows_icon(uint8_t *exe, size_t n, const uint8_t icon[ST_ICON * ST_ICON], const uint32_t pal[5]) {
    int done = 0;
    int count = KBS_WINICON[4] | KBS_WINICON[5] << 8;
    for (int i = 0; i < count; i++) {
        const uint8_t *e = KBS_WINICON + 6 + 16 * i;
        size_t len = rd32le(e + 8), off = rd32le(e + 12);
        int side = e[0] ? e[0] : 256, k = side / ST_ICON;
        size_t at = find_bytes(exe, n, KBS_WINICON + off, len);
        if (at >= n) continue;
        /* the same shape: a 40-byte header, the pixels from the bottom row up (blue, green, red, how solid), and a
         * bit for every see-through pixel */
        uint8_t *px = exe + at + 40, *mask = px + (size_t)side * (size_t)side * 4;
        size_t row = (size_t)((side + 31) / 32 * 4);
        memset(px, 0, len - 40);
        for (int y = 0; y < side; y++)
            for (int x = 0; x < side; x++) {
                uint8_t v = icon[((side - 1 - y) / k) * ST_ICON + x / k];
                if (v < 5) {
                    uint8_t *q = px + ((size_t)y * (size_t)side + (size_t)x) * 4;
                    q[0] = (uint8_t)pal[v]; q[1] = (uint8_t)(pal[v] >> 8); q[2] = (uint8_t)(pal[v] >> 16); q[3] = 255;
                } else mask[(size_t)y * row + (size_t)(x / 8)] |= (uint8_t)(0x80 >> (x % 8));
            }
        done++;
    }
    return done;
}

bool st_make_windows(const st_project *p, const char *kbx, const char *player, const char *out_dir, st_standalone *r,
                     char *err, int errlen) {
    memset(r, 0, sizeof *r);
    if (!check_kbx(kbx, err, errlen)) return false;
    if (!st_binary_kind(player, r->kind, sizeof r->kind) || !is_windows_kind(r->kind))
        return fail(err, errlen, "%s is not a player for Windows", player ? player : "(none)");
    char slug[40], name[ST_NAME_MAX + 8], folder_name[80], path[1400];
    st_slug(p->name, "game", slug, sizeof slug);
    file_name(p->name, name, sizeof name, true);
    snprintf(folder_name, sizeof folder_name, "%s-%s", slug, r->kind);
    size_t n = 0;
    uint8_t *exe = read_file(player, &n);
    if (!exe) return fail(err, errlen, "Cannot read the player %s", player);
    /* kirabako-run is a console program; a game should not open a black window behind it */
    size_t pe = n > 64 ? rd32le(exe + 60) : n;
    if (pe + 24 + 70 < n && exe[pe + 24 + 68] == 3) exe[pe + 24 + 68] = 2;
    uint32_t pal[5];
    int icons = icon_pal(p, pal) ? st_windows_icon(exe, n, p->icon, pal) : 0;
    bool needs_sdl = find_bytes(exe, n, (const uint8_t *)"SDL2.dll", 9) < n;
    if (!fresh_folder(out_dir, folder_name, r->folder, sizeof r->folder, err, errlen)) { free(exe); return false; }
    { char nm[ST_NAME_MAX + 16]; cat3(nm, sizeof nm, "/", name, ".exe"); cat3(r->main, sizeof r->main, r->folder, nm, ""); }
    bool ok = write_file(r->main, exe, n, 0755);
    free(exe);
    if (!ok) return fail(err, errlen, "Cannot write %s", r->main);
    snprintf(path, sizeof path, "%s/game.kbx", r->folder);
    if (!copy_file(kbx, path, 0644)) return fail(err, errlen, "Cannot copy %s", kbx);
    bool have_sdl = false;
    if (needs_sdl) {   /* a player built with SDL2 beside it, not inside it */
        char from[1400], dir[1100];
        dir_of(player, dir, sizeof dir);
        snprintf(from, sizeof from, "%s/SDL2.dll", dir);
        snprintf(path, sizeof path, "%s/SDL2.dll", r->folder);
        have_sdl = exists(from) && copy_file(from, path, 0644);
    }
    snprintf(r->notes, sizeof r->notes, "%s%s", needs_sdl && !have_sdl ? "This player needs SDL2.dll, which was not next to it: put it in the folder. " :
             "Needs nothing installed. ", icons || !p->has_icon ? "Share the whole folder, as a zip file." : "The game's icon could not be put in this player.");
    char about[ST_NAME_MAX * 3 + ST_DESC_MAX + 64], readme[4096];
    about_game(p, about, sizeof about);
    snprintf(readme, sizeof readme,
             "%s\n"
             "Made with Kirabako Studio, for %s.\n\n"
             "To play: if this came as a zip file, unpack all of it first. Then double-click \"%s\".\n"
             "(Keep game.kbx next to it.)\n\n"
             "The first time, Windows may show \"Windows protected your PC\", because the program is not signed by a\n"
             "registered company. Then: More info, and Run anyway.\n\n"
             "%s\n"
             "Saved games are kept in %%APPDATA%%\\Kirabako\\saves (paste that into Explorer's address bar).\n",
             about, kind_words(r->kind), name, CONTROLS);
    snprintf(path, sizeof path, "%s/READ ME.txt", r->folder);
    if (!write_text(path, readme)) return fail(err, errlen, "Cannot write %s", path);
    return true;
}

bool st_make_cubexx(const st_project *p, const char *kbx, const char *overlay, bool autostart, const char *out_dir,
                    st_standalone *r, char *err, int errlen) {
    memset(r, 0, sizeof *r);
    if (!check_kbx(kbx, err, errlen)) return false;
    bool with_os = overlay && overlay[0];
    if (with_os && !exists(overlay)) return fail(err, errlen, "Kirabako for the CubeXX was not found at %s", overlay);
    snprintf(r->kind, sizeof r->kind, "rg-cubexx");
    char slug[40], folder_name[80], path[1400], dir[1300];
    st_slug(p->name, "game", slug, sizeof slug);
    snprintf(folder_name, sizeof folder_name, "%s-rg-cubexx", slug);
    if (!fresh_folder(out_dir, folder_name, r->folder, sizeof r->folder, err, errlen)) return false;
    snprintf(dir, sizeof dir, "%s/SHARE/kirabako", r->folder);
    if (!kb_platform_mkdirs(dir)) return fail(err, errlen, "Cannot make %s", dir);
    { char nm[64]; cat3(nm, sizeof nm, "/", slug, ".kbx"); cat3(r->main, sizeof r->main, dir, nm, ""); }
    if (!copy_file(kbx, r->main, 0644)) return fail(err, errlen, "Cannot copy %s", kbx);
    if (autostart) {
        char line[200];
        snprintf(line, sizeof line, "%s\n", p->id);
        snprintf(path, sizeof path, "%s/autostart.txt", dir);
        if (!write_text(path, line)) return fail(err, errlen, "Cannot write %s", path);
    }
    if (with_os) {
        snprintf(dir, sizeof dir, "%s/KNULLI/boot", r->folder);
        snprintf(path, sizeof path, "%s/overlay", dir);
        if (!kb_platform_mkdirs(dir) || !copy_file(overlay, path, 0644)) return fail(err, errlen, "Cannot copy Kirabako's overlay into %s", dir);
    }
    snprintf(r->notes, sizeof r->notes, "%s%s", with_os ? "Kirabako itself is in KNULLI/boot. " : "",
             autostart ? "The console starts this game when it is switched on." : "The game appears in the console's Library.");
    char about[ST_NAME_MAX * 3 + ST_DESC_MAX + 64], readme[6000], os_part[1800] = "", auto_part[700] = "";
    about_game(p, about, sizeof about);
    if (with_os)
        snprintf(os_part, sizeof os_part,
                 "Kirabako itself (only for a card that does not have it yet):\n"
                 "  The card needs KNULLI for the RG CubeXX (knulli.org) written to it with balenaEtcher. Put the card in\n"
                 "  this computer: a drive called KNULLI appears. Copy the boot folder from this folder's KNULLI folder\n"
                 "  onto it, so the drive has boot/overlay (replace it if it is there). Eject, put the card in the\n"
                 "  console's left slot and switch on; the first start takes longer.\n\n");
    if (autostart)
        snprintf(auto_part, sizeof auto_part,
                 "This game starts as soon as the console is switched on (autostart.txt names it). Hold START and SELECT\n"
                 "for a second to get to the Kirabako menu. To stop it starting by itself, delete kirabako/autostart.txt\n"
                 "from the SHARE drive.\n\n");
    snprintf(readme, sizeof readme,
             "%s\n"
             "Made with Kirabako Studio, for the Anbernic RG CubeXX running Kirabako.\n\n"
             "%s"
             "The game, on a card with a drive called KIRABAKO (it starts straight into Kirabako):\n"
             "  Copy the files from this folder's SHARE/kirabako folder into the drive's Games folder. Eject, put the\n"
             "  card back and switch on: the game is in the Library.\n\n"
             "The game, on a KNULLI card:\n"
             "  With the card in this computer, a drive called SHARE appears (switch the console on once with the card\n"
             "  first if it is new: KNULLI makes SHARE then). Copy the kirabako folder from this folder's SHARE folder\n"
             "  onto it (merge it with a kirabako folder that is there). Eject, put the card back and switch on: the\n"
             "  game is in the Library%s.\n\n"
             "Or, with either: put %s.kbx on a second card (FAT32 or exFAT) in the console's right-hand slot and open SD Card.\n\n"
             "%s"
             "Buttons: D-pad or left stick, Y = A, B or X = B, A = C, L1 or L2 = L, R1 or R2 = R, START, SELECT.\n",
             about, os_part, autostart ? " and starts by itself" : "", slug, auto_part);
    snprintf(path, sizeof path, "%s/READ ME.txt", r->folder);
    if (!write_text(path, readme)) return fail(err, errlen, "Cannot write %s", path);
    return true;
}

bool st_cubexx_install(const st_standalone *r, const st_place *to, char *out, int outlen, char *err, int errlen) {
    if (to->kind != ST_PLACE_CUBEXX) return fail(err, errlen, "%s is not an RG CubeXX's KIRABAKO or SHARE drive", to->name);
    char copied[1300];
    if (!st_copy_cartridge(r->main, to, copied, sizeof copied, err, errlen)) return false;
    char src[1300], dst[1300], id[200] = "";
    snprintf(src, sizeof src, "%s/SHARE/kirabako/autostart.txt", r->folder);
    snprintf(dst, sizeof dst, "%s/autostart.txt", to->dest);
    {   /* this game's ID, from the copy */
        char cerr[200];
        kb_cart_result res;
        kb_cart *c = kb_cart_open(copied, &res, cerr, sizeof cerr);
        if (c) { snprintf(id, sizeof id, "%s", kb_cart_info(c)->id); kb_cart_close(c); }
    }
    bool autostart = exists(src);
    if (autostart) {
        if (!copy_file(src, dst, 0644)) return fail(err, errlen, "Cannot write autostart.txt on %s", to->name);
    } else if (exists(dst) && id[0]) {   /* an autostart.txt naming this game: this one should not start by itself */
        size_t n = 0;
        uint8_t *d = read_file(dst, &n);
        if (d) {
            size_t k = strlen(id);
            const char *t = (const char *)d;
            size_t i = 0;
            while (i < n && (t[i] == ' ' || t[i] == '\t')) i++;
            bool same = n - i >= k && !memcmp(t + i, id, k) && (n - i == k || t[i + k] == '\n' || t[i + k] == '\r' || t[i + k] == ' ');
            free(d);
            if (same) remove(dst);
        }
    }
    if (out && outlen > 0)
        snprintf(out, (size_t)outlen, "Copied to %.900s%s", copied, autostart ? ", with autostart.txt: it starts when the console is switched on" : "");
    return true;
}

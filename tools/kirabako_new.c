/* kirabako-new — start a new cartridge from one of the SDK templates.
 *
 *   kirabako-new my-game                         a Lua game (sdk/template)
 *   kirabako-new --template 3d my-racer          a Lua game with a 3D scene (sdk/template-3d)
 *   kirabako-new --template native my-demo       a native C cartridge with a Makefile (sdk/native-template)
 *
 * The new folder gets its own id, name, developer and palette in manifest.json, and is checked by opening it the
 * way the console does. */
#define _DEFAULT_SOURCE
#include "kirabako/kb_platform.h"
#include "kirabako/kirabako.h"
#include "kirabako/kb_cart.h"
#include "kirabako/kb_json.h"
#include "tool_util.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>

/* ------------------------------------------------------------------ small string helpers */
typedef struct { char *p; size_t n, cap; } str;
static bool sput(str *s, const char *d, size_t n) {
    if (s->n + n + 1 > s->cap) {
        size_t nc = s->cap ? s->cap * 2 : 1024;
        while (nc < s->n + n + 1) nc *= 2;
        char *q = realloc(s->p, nc);
        if (!q) return false;
        s->p = q; s->cap = nc;
    }
    memcpy(s->p + s->n, d, n);
    s->n += n;
    s->p[s->n] = 0;
    return true;
}
/* every occurrence of `from` in text → `to` (new string; caller frees) */
static char *replace_all(const char *text, const char *from, const char *to) {
    str o = { 0 };
    size_t fl = strlen(from);
    const char *p = text;
    if (!fl) { sput(&o, text, strlen(text)); return o.p; }
    for (const char *q; (q = strstr(p, from)); p = q + fl) {
        if (!sput(&o, p, (size_t)(q - p)) || !sput(&o, to, strlen(to))) { free(o.p); return NULL; }
    }
    if (!sput(&o, p, strlen(p))) { free(o.p); return NULL; }
    return o.p;
}
/* a JSON string literal for s */
static void json_quote(const char *s, char *out, size_t cap) {
    size_t n = 0;
    out[n++] = '"';
    for (; *s && n + 8 < cap; s++) {
        if (*s == '"' || *s == '\\') { out[n++] = '\\'; out[n++] = *s; }
        else if ((unsigned char)*s < 0x20) n += (size_t)snprintf(out + n, cap - n, "\\u%04x", (unsigned char)*s);
        else out[n++] = *s;
    }
    out[n++] = '"';
    out[n] = 0;
}

static char *read_text(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    str s = { 0 };
    char buf[8192];
    size_t r;
    while ((r = fread(buf, 1, sizeof buf, f)) > 0) if (!sput(&s, buf, r)) { free(s.p); fclose(f); return NULL; }
    fclose(f);
    if (!s.p) sput(&s, "", 0);
    if (len) *len = s.n;
    return s.p;
}
static bool write_text(const char *path, const char *d, size_t n) {
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(d, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}
static bool is_dir(const char *p) { struct stat st; return stat(p, &st) == 0 && S_ISDIR(st.st_mode); }
static bool exists(const char *p) { struct stat st; return stat(p, &st) == 0; }

/* ------------------------------------------------------------------ copying a template */
typedef struct {
    const char *from[4];
    const char *to[4];
    int n;
} subst;

static bool text_file(const char *name) {
    const char *dot = strrchr(name, '.');
    return !strcmp(name, "Makefile") || (dot && (!strcmp(dot, ".lua") || !strcmp(dot, ".md") || !strcmp(dot, ".c") ||
                                                 !strcmp(dot, ".h") || !strcmp(dot, ".txt") || !strcmp(dot, ".csv")));
}
static bool skip_entry(const char *name) {
    const char *dot = strrchr(name, '.');
    return name[0] == '.' || !strcmp(name, "bin") || (dot && (!strcmp(dot, ".o") || !strcmp(dot, ".kbx") || !strcmp(dot, ".so") ||
                                                             !strcmp(dot, ".dylib") || !strcmp(dot, ".dll")));
}

static bool copy_tree(const char *src, const char *dst, const subst *sb, int *files) {
    DIR *d = opendir(src);
    if (!d) { fprintf(stderr, "kirabako-new: cannot read %s\n", src); return false; }
    if (mkdir(dst, 0755) != 0 && errno != EEXIST) { fprintf(stderr, "kirabako-new: cannot create %s: %s\n", dst, strerror(errno)); closedir(d); return false; }
    bool ok = true;
    struct dirent *e;
    while (ok && (e = readdir(d))) {
        if (skip_entry(e->d_name)) continue;
        char s[PATH_MAX], t[PATH_MAX];
        if (snprintf(s, sizeof s, "%s/%s", src, e->d_name) >= (int)sizeof s || snprintf(t, sizeof t, "%s/%s", dst, e->d_name) >= (int)sizeof t) { ok = false; break; }
        if (is_dir(s)) { ok = copy_tree(s, t, sb, files); continue; }
        size_t n;
        char *data = read_text(s, &n);
        if (!data) { fprintf(stderr, "kirabako-new: cannot read %s\n", s); ok = false; break; }
        if (text_file(e->d_name) && strcmp(e->d_name, "manifest.json")) {
            for (int i = 0; i < sb->n; i++) {
                char *r = replace_all(data, sb->from[i], sb->to[i]);
                if (!r) { free(data); data = NULL; break; }
                free(data);
                data = r;
            }
            if (!data) { ok = false; break; }
            n = strlen(data);
        }
        if (!write_text(t, data, n)) { fprintf(stderr, "kirabako-new: cannot write %s\n", t); ok = false; }
        free(data);
        (*files)++;
    }
    closedir(d);
    return ok;
}

/* ------------------------------------------------------------------ finding the SDK */
static bool try_sdk(const char *dir, const char *tmpl, char *out, size_t cap) {
    char p[PATH_MAX];
    if (snprintf(p, sizeof p, "%s/%s/manifest.json", dir, tmpl) >= (int)sizeof p || !exists(p)) return false;
    char real[PATH_MAX];
    if (!realpath(dir, real)) return false;
    snprintf(out, cap, "%s", real);
    return true;
}
static bool find_sdk(const char *argv0, const char *given, const char *tmpl, char *out, size_t cap) {
    if (given) return try_sdk(given, tmpl, out, cap);
    const char *env = getenv("KIRABAKO_SDK");
    if (env && try_sdk(env, tmpl, out, cap)) return true;
    char exe[PATH_MAX];
    if (tool_exe_dir(argv0, exe, sizeof exe)) {   /* also when it is found on the PATH, or through a link */
        static const char *const rel[] = { "/../sdk", "/sdk", "/../share/kirabako/sdk", "/../../sdk" };
        for (size_t i = 0; i < sizeof rel / sizeof *rel; i++) {
            char p[PATH_MAX];
            snprintf(p, sizeof p, "%s%s", exe, rel[i]);
            if (try_sdk(p, tmpl, out, cap)) return true;
        }
    }
#ifdef KB_SOURCE_DIR
    if (try_sdk(KB_SOURCE_DIR "/sdk", tmpl, out, cap)) return true;
#endif
    return false;
}

/* ------------------------------------------------------------------ names */
static void slug_of(const char *path, char *out, size_t cap) {
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    size_t n = 0;
    for (const char *p = base; *p && n + 1 < cap; p++) {
        char c = (char)tolower((unsigned char)*p);
        if (isalnum((unsigned char)c)) out[n++] = c;
        else if (n && out[n - 1] != '-') out[n++] = '-';
    }
    while (n && out[n - 1] == '-') n--;
    out[n] = 0;
    if (!n) snprintf(out, cap, "my-game");
}
static void title_of(const char *path, char *out, size_t cap) {   /* star-dash, star_dash -> Star Dash; letters like É stay */
    const char *base = strrchr(path, '/');
    size_t n = 0;
    bool up = true;
    for (const char *p = base ? base + 1 : path; *p && n + 1 < cap; p++) {
        if (*p == '-' || *p == '_' || *p == ' ' || *p == '.') { if (n && !up) out[n++] = ' '; up = true; continue; }
        out[n++] = up ? (char)toupper((unsigned char)*p) : *p;
        up = false;
    }
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
    if (!n) snprintf(out, cap, "My Game");
}

/* a path to paste into a terminal: in quotes when it has a space or another character a shell would take apart */
static const char *quoted(const char *path, char *buf, size_t cap) {
    if (!path[strcspn(path, " \t&;()<>|*?[]#~'$`!")]) return path;
    snprintf(buf, cap, "\"%s\"", path);
    return buf;
}

static void usage(void) {
    puts("kirabako-new " KB_VERSION_STRING " — start a new cartridge\n"
         "\n"
         "usage: kirabako-new [options] FOLDER\n"
         "  --template T      lua (default), 3d or native\n"
         "  --name NAME       shown in the Library (default: from the folder name)\n"
         "  --id ID           reverse-domain id, e.g. com.yourname.my-game (default: com.example.<folder>)\n"
         "  --developer NAME  you\n"
         "  --palette P       a theme name (Kawaii, Midnight, ...) or five colours \"#1a1c2c,#3b5d38,...\"\n"
         "  --sdk DIR         where the templates are (default: found next to this program or the source tree)");
}

int main(int argc, char **argv) {
    kb_platform_args(&argc, &argv);
    const char *tmpl_name = "lua", *name = NULL, *id = NULL, *dev = NULL, *palette = NULL, *sdk_given = NULL, *dest = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        bool takes = !strcmp(a, "--template") || !strcmp(a, "--name") || !strcmp(a, "--id") || !strcmp(a, "--developer") ||
                     !strcmp(a, "--palette") || !strcmp(a, "--sdk");
        if (takes && !v) { fprintf(stderr, "kirabako-new: %s needs a value\n", a); return 2; }
        if (!strcmp(a, "--template")) tmpl_name = argv[++i];
        else if (!strcmp(a, "--name")) name = argv[++i];
        else if (!strcmp(a, "--id")) id = argv[++i];
        else if (!strcmp(a, "--developer")) dev = argv[++i];
        else if (!strcmp(a, "--palette")) palette = argv[++i];
        else if (!strcmp(a, "--sdk")) sdk_given = argv[++i];
        else if (a[0] == '-') { fprintf(stderr, "kirabako-new: unknown option %s (try --help)\n", a); return 2; }
        else if (!dest) dest = a;
        else { fprintf(stderr, "kirabako-new: one folder at a time\n"); return 2; }
    }
    if (!dest) { usage(); return 2; }
    const char *tmpl = !strcmp(tmpl_name, "lua") ? "template" : !strcmp(tmpl_name, "3d") ? "template-3d" :
                       !strcmp(tmpl_name, "native") ? "native-template" : NULL;
    if (!tmpl) { fprintf(stderr, "kirabako-new: --template is lua, 3d or native\n"); return 2; }
    char sdk[PATH_MAX];
    if (!find_sdk(argv[0], sdk_given, tmpl, sdk, sizeof sdk)) {
        fprintf(stderr, "kirabako-new: cannot find the SDK templates (sdk/%s); pass --sdk DIR or set KIRABAKO_SDK\n", tmpl);
        return 1;
    }
    if (exists(dest)) {
        DIR *d = opendir(dest);
        bool empty = d != NULL;
        struct dirent *e;
        while (d && (e = readdir(d))) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { empty = false; break; }
        if (d) closedir(d);
        if (!empty) { fprintf(stderr, "kirabako-new: %s already exists and is not an empty folder\n", dest); return 1; }
    }

    /* the template's own values, to replace */
    char src[PATH_MAX + 32], mpath[PATH_MAX + 64];
    if (snprintf(src, sizeof src, "%s/%s", sdk, tmpl) >= (int)sizeof src ||
        snprintf(mpath, sizeof mpath, "%s/manifest.json", src) >= (int)sizeof mpath) { fprintf(stderr, "kirabako-new: path too long\n"); return 1; }
    size_t mlen;
    char *manifest = read_text(mpath, &mlen);
    kb_json_doc doc;
    if (!manifest || !kb_json_parse(manifest, mlen, &doc)) { fprintf(stderr, "kirabako-new: the template manifest %s is unreadable\n", mpath); free(manifest); return 1; }
    char old_id[128], old_name[128], old_dev[128];
    snprintf(old_id, sizeof old_id, "%s", kb_json_string(kb_json_get(doc.root, "id"), ""));
    snprintf(old_name, sizeof old_name, "%s", kb_json_string(kb_json_get(doc.root, "name"), ""));
    snprintf(old_dev, sizeof old_dev, "%s", kb_json_string(kb_json_get(doc.root, "developer"), ""));
    const kb_json *old_pal = kb_json_get(doc.root, "palette");
    char old_pal_line[160] = "";
    if (old_pal && old_pal->type == KB_JSON_STRING) snprintf(old_pal_line, sizeof old_pal_line, "\"palette\": \"%s\"", old_pal->string);
    kb_json_free(&doc);

    char slug[96], title[96], def_id[160];
    slug_of(dest, slug, sizeof slug);
    title_of(dest, title, sizeof title);
    snprintf(def_id, sizeof def_id, "com.example.%s", slug);
    if (!name) name = title;
    if (!id) id = def_id;
    if (!dev) dev = old_dev;
    /* ids: lowercase letters, digits, dots and dashes, as the console expects */
    for (const char *p = id; *p; p++)
        if (!(islower((unsigned char)*p) || isdigit((unsigned char)*p) || *p == '.' || *p == '-' || *p == '_')) {
            fprintf(stderr, "kirabako-new: --id may only use a-z, 0-9, '.', '-' and '_' (e.g. com.yourname.%s)\n", slug);
            free(manifest);
            return 2;
        }

    /* manifest: replace the values (keeps the template's layout and comments-free JSON) */
    char q[3][300], line_from[3][320], line_to[3][320];
    const char *keys[3] = { "id", "name", "developer" }, *olds[3] = { old_id, old_name, old_dev }, *news[3] = { id, name, dev };
    char *m = manifest;
    for (int k = 0; k < 3; k++) {
        char oq[300];
        json_quote(olds[k], oq, sizeof oq);
        json_quote(news[k], q[k], sizeof q[k]);
        if (snprintf(line_from[k], sizeof line_from[k], "\"%s\": %s", keys[k], oq) >= (int)sizeof line_from[k] ||
            snprintf(line_to[k], sizeof line_to[k], "\"%s\": %s", keys[k], q[k]) >= (int)sizeof line_to[k]) {
            fprintf(stderr, "kirabako-new: a name or id is too long\n");
            free(m);
            return 2;
        }
        char *r = replace_all(m, line_from[k], line_to[k]);
        free(m);
        m = r;
        if (!m) return 1;
    }
    if (palette && old_pal_line[0]) {
        char pal_line[200];
        if (strchr(palette, '#')) {
            /* five colours */
            char tmp[200], parts[5][16];
            int n = 0;
            snprintf(tmp, sizeof tmp, "%s", palette);
            for (char *tok = strtok(tmp, ", "); tok && n < 6; tok = strtok(NULL, ", ")) {
                if (n < 5) snprintf(parts[n], sizeof parts[n], "%s", tok);
                n++;
            }
            bool ok = n == 5;
            for (int i = 0; ok && i < 5; i++) {
                ok = parts[i][0] == '#' && strlen(parts[i]) == 7;
                for (int j = 1; ok && j < 7; j++) ok = isxdigit((unsigned char)parts[i][j]) != 0;
            }
            if (!ok) { fprintf(stderr, "kirabako-new: --palette needs five colours like \"#1a1c2c,#3b5d38,#7ba05b,#a7d8ef,#fff1d0\"\n"); free(m); return 2; }
            snprintf(pal_line, sizeof pal_line, "\"palette\": [\"%s\", \"%s\", \"%s\", \"%s\", \"%s\"]", parts[0], parts[1], parts[2], parts[3], parts[4]);
        } else {
            int t = kb_theme_find(palette);
            if (t < 0) { fprintf(stderr, "kirabako-new: no theme called \"%s\"\n", palette); free(m); return 2; }
            snprintf(pal_line, sizeof pal_line, "\"palette\": \"%s\"", kb_theme_get(t)->name);
        }
        char *r = replace_all(m, old_pal_line, pal_line);
        free(m);
        m = r;
        if (!m) return 1;
    }

    /* other text files: the name in comments, and for the native template the paths in its Makefile */
    char kirabako_root[PATH_MAX + 8], root_line_to[2 * PATH_MAX + 64], kbx_to[160], exe[PATH_MAX];
    if (snprintf(kirabako_root, sizeof kirabako_root, "%s/..", sdk) >= (int)sizeof kirabako_root) return 1;
    char real_root[PATH_MAX + 8];
    if (!realpath(kirabako_root, real_root)) memcpy(real_root, kirabako_root, sizeof real_root);
    /* the other programs are beside this one, whatever the build folder is called */
    if (tool_exe_dir(argv[0], exe, sizeof exe)) snprintf(root_line_to, sizeof root_line_to, "KIRABAKO ?= %s\nKB_BUILD ?= %s", real_root, exe);
    else snprintf(root_line_to, sizeof root_line_to, "KIRABAKO ?= %s", real_root);
    char old_kbx[160];
    snprintf(old_kbx, sizeof old_kbx, "%s.kbx", "native-template");
    snprintf(kbx_to, sizeof kbx_to, "%s.kbx", slug);
    subst sb = { { old_name, "KIRABAKO ?= ../..", old_kbx, NULL }, { name, root_line_to, kbx_to, NULL }, 3 };
    int files = 0;
    if (!copy_tree(src, dest, &sb, &files)) { free(m); return 1; }
    char out_manifest[PATH_MAX];
    snprintf(out_manifest, sizeof out_manifest, "%s/manifest.json", dest);
    bool ok = write_text(out_manifest, m, strlen(m));
    free(m);
    if (!ok) { fprintf(stderr, "kirabako-new: cannot write %s\n", out_manifest); return 1; }

    /* open it the way the console does (native cartridges need building first, so only their manifest is read) */
    if (strcmp(tmpl, "native-template")) {
        char err[256] = "";
        kb_cart_result r;
        kb_cart *c = kb_cart_open(dest, &r, err, sizeof err);
        if (!c) { fprintf(stderr, "kirabako-new: the new cartridge does not open: %s\n", err); return 1; }
        kb_cart_close(c);
    }
    printf("created %s (%d files) from sdk/%s\n  id    %s\n  name  %s\n\n", dest, files, tmpl, id, name);
    char qd[PATH_MAX + 8];
    const char *d = quoted(dest, qd, sizeof qd);
    if (!strcmp(tmpl, "native-template"))
        printf("next:\n  cd %s && make && make run\n", d);
    else
        printf("next:\n  kirabako-run --watch %s     play it; it starts again when you save a file\n  kirabako-pack check %s      check it\n"
               "  kirabako-pack pack %s %s.kbx\nthe game is in %s/game/main.lua\n", d, d, d, slug, dest);
    return 0;
}

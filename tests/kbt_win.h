/* The tests start programs with small shell lines. Windows has another shell, so on Windows this runs the few forms
 * they use: [cd / &&] [env NAME='value' ...] 'program' arguments... > 'file' 2>&1   and   rm -rf 'folder' */
#ifndef KBT_WIN_H
#define KBT_WIN_H
#ifdef _WIN32
#include <windows.h>

static void kbt_rm_tree(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode)) kbt_rm_tree(p);
        else remove(p);
    }
    closedir(d);
    rmdir(dir);
}

static int kbt_sh(const char *s) {
    enum { MAXW = 64 };
    char *buf = malloc(strlen(s) + 2), *w[MAXW], *o = buf;
    int n = 0;
    while (*s && n < MAXW) {                    /* words; '...' keeps everything inside it */
        while (*s == ' ') s++;
        if (!*s) break;
        w[n++] = o;
        for (bool q = false; *s && (q || *s != ' '); s++) { if (*s == '\'') q = !q; else *o++ = *s; }
        *o++ = 0;
    }
    if (n >= 3 && !strcmp(w[0], "rm") && !strcmp(w[1], "-rf")) { for (int i = 2; i < n; i++) kbt_rm_tree(w[i]); free(buf); return 0; }
    if (n > 4 && !strcmp(w[0], "find")) {        /* find 'folder' -type f | head -1 > 'file' */
        DIR *d = opendir(w[1]);
        struct dirent *e;
        FILE *f = fopen(w[n - 1], "wb");
        while (d && f && (e = readdir(d))) if (e->d_name[0] != '.') { fprintf(f, "%s/%s\n", w[1], e->d_name); break; }
        if (d) closedir(d);
        if (f) fclose(f);
        free(buf);
        return f ? 0 : 1;
    }
    int i = 0, rc = -1;
    if (n > 3 && !strcmp(w[0], "cd")) i = 3;
    if (i < n && !strcmp(w[i], "env"))
        for (i++; i < n && strchr(w[i], '='); i++) { char *v = strchr(w[i], '='); *v = 0; setenv(w[i], v + 1, 1); }
    wchar_t *cmd = calloc(32768, sizeof *cmd), wide[4096];
    HANDLE out = INVALID_HANDLE_VALUE;
    size_t k = 0;
    for (; i < n && k < 28000; i++) {
        if (!strcmp(w[i], ">") && i + 1 < n) {
            SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
            MultiByteToWideChar(CP_UTF8, 0, w[++i], -1, wide, 4096);
            out = CreateFileW(wide, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS, 0, NULL);
            continue;
        }
        if (!strcmp(w[i], "2>&1")) continue;
        cmd[k++] = L'"';
        k += (size_t)MultiByteToWideChar(CP_UTF8, 0, w[i], -1, cmd + k, (int)(32000 - k)) - 1;
        cmd[k++] = L'"';
        cmd[k++] = L' ';
    }
    STARTUPINFOW si = { .cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = out, .hStdError = out };
    PROCESS_INFORMATION pi;
    if (CreateProcessW(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) {
        DWORD code = 1;
        WaitForSingleObject(pi.hProcess, INFINITE);
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        rc = (int)code;
    }
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    free(cmd);
    free(buf);
    return rc;
}
#undef system
#define system(c) kbt_sh(c)

/* links need Windows' developer mode (and Wine does not show them as links) */
static inline bool kbt_links_work(const char *folder) {
    char a[600], b[600];
    struct stat st;
    snprintf(a, sizeof a, "%s/kbt-real", folder);
    snprintf(b, sizeof b, "%s/kbt-link", folder);
    FILE *f = fopen(a, "wb");
    if (f) fclose(f);
    bool ok = symlink(a, b) == 0 && lstat(b, &st) == 0 && S_ISLNK(st.st_mode);
    remove(b);
    remove(a);
    if (!ok) printf("  (links cannot be made here: those checks are left out)\n");
    return ok;
}
#else
static inline bool kbt_links_work(const char *folder) { (void)folder; return true; }
#endif
#endif

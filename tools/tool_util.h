/* Shared by the command-line tools: where this program is, and which cartridge a file belongs to. */
#ifndef KB_TOOL_UTIL_H
#define KB_TOOL_UTIL_H

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

/* the folder this program is in, without the trailing '/' */
static inline bool tool_exe_dir(const char *argv0, char *out, size_t cap) {
    char p[PATH_MAX] = "";
#if defined(_WIN32)
    if (!kb_win_exe_path(p, sizeof p)) p[0] = 0;
#elif defined(__APPLE__)
    char raw[PATH_MAX];
    uint32_t n = sizeof raw;
    if (_NSGetExecutablePath(raw, &n) != 0 || !realpath(raw, p)) p[0] = 0;
#else
    ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
    p[n > 0 ? n : 0] = 0;
#endif
    if (!p[0] && (!argv0 || !strchr(argv0, '/') || !realpath(argv0, p))) return false;
    char *slash = strrchr(p, '/');
    if (!slash) return false;
    *slash = 0;
    snprintf(out, cap, "%s", p[0] ? p : "/");
    return true;
}

/* The cartridge folder a file or folder is inside: `path` cut after the nearest folder above it with a manifest.json
 * ("." when that is where the tool runs). *rel is the rest, as the cartridge names it. */
static inline bool tool_cart_of(const char *path, char *folder, size_t cap, const char **rel) {
    size_t n = strlen(path);
    if (n + 1 > cap) return false;
    for (;;) {
        while (n && path[n - 1] != '/') n--;
        char m[PATH_MAX + 16];
        struct stat st;
        if (snprintf(m, sizeof m, "%.*smanifest.json", (int)n, path) >= (int)sizeof m) return false;
        if (stat(m, &st) == 0 && S_ISREG(st.st_mode)) {
            *rel = path + n;
            if (n > 1) n--;   /* without its '/' */
            if (n) { memcpy(folder, path, n); folder[n] = 0; }
            else snprintf(folder, cap, ".");
            return true;
        }
        if (!n) return false;
        n--;
    }
}
#endif

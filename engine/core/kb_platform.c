/* Kirabako — OS services. POSIX (macOS + Linux); on Windows through platform/windows. */
#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE
#endif
#include "kirabako/kb_platform.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

long kb_platform_rss_kb(void) {
#if defined(__APPLE__)
    mach_task_basic_info_data_t info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&info, &count) != KERN_SUCCESS) return -1;
    return (long)(info.resident_size / 1024);
#elif defined(__linux__)
    FILE *f = fopen("/proc/self/statm", "r");
    if (!f) return -1;
    long pages = 0, rss = 0;
    int n = fscanf(f, "%ld %ld", &pages, &rss);
    fclose(f);
    if (n != 2) return -1;
    return rss * (sysconf(_SC_PAGESIZE) / 1024);
#elif defined(_WIN32)
    return kb_win_rss_kb();
#else
    return -1;
#endif
}

long kb_platform_total_kb(void) {
#if defined(__APPLE__)
    uint64_t bytes = 0;
    size_t len = sizeof bytes;
    if (sysctlbyname("hw.memsize", &bytes, &len, NULL, 0) != 0 || !bytes) return -1;
    return (long)(bytes / 1024);
#elif defined(__linux__)
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return -1;
    char line[128];
    long kb = -1;
    while (fgets(line, sizeof line, f))
        if (sscanf(line, "MemTotal: %ld kB", &kb) == 1) break;
    fclose(f);
    if (kb <= 0) return -1;
    const long step = 256L * 1024;   /* a Pi 3B reports about 900 MB of its 1 GB */
    return kb >= step ? (kb + step - 1) / step * step : kb;
#elif defined(_WIN32)
    return kb_win_total_kb();
#else
    return -1;
#endif
}

void kb_platform_format_memory(long used_kb, long total_kb, char *buf, size_t cap) {
    if (!buf || !cap) return;
    char used[32], total[32];
    if (used_kb >= 0) snprintf(used, sizeof used, "%.1f MB", (double)used_kb / 1024.0);
    if (total_kb > 0) {
        double mb = (double)total_kb / 1024.0;
        if (mb >= 1024.0) {
            double gb = mb / 1024.0;
            if (gb - (double)(long)gb < 0.05) snprintf(total, sizeof total, "%ld GB", (long)gb);
            else snprintf(total, sizeof total, "%.1f GB", gb);
        } else snprintf(total, sizeof total, "%ld MB", (long)(mb + 0.5));
    }
    if (used_kb >= 0 && total_kb > 0) snprintf(buf, cap, "%s of %s", used, total);
    else if (used_kb >= 0) snprintf(buf, cap, "%s", used);
    else if (total_kb > 0) snprintf(buf, cap, "? of %s", total);
    else snprintf(buf, cap, "unknown");
}

bool kb_platform_file_exists(const char *path) {
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

#ifdef _WIN32
#define KB_OTHER_SLASH '\\'
#else
#define KB_OTHER_SLASH '/'
#endif

void kb_platform_args(int *argc, char ***argv) {
#ifdef _WIN32
    kb_win_main(argc, argv);
#else
    (void)argc; (void)argv;
#endif
}

bool kb_platform_mkdirs(const char *path) {
    if (!path || !*path || strlen(path) >= 1024) return false;
    char tmp[1024];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/' || *p == KB_OTHER_SLASH) {
            char was = *p;
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
            *p = was;
        }
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return false;
    struct stat st;
    return stat(tmp, &st) == 0 && S_ISDIR(st.st_mode);
}

bool kb_platform_config_dir(char *buf, size_t cap) {
    if (!buf || cap < 2) return false;
    const char *over = getenv("KIRABAKO_CONFIG_DIR");
    int n;
    if (over && *over) {
        n = snprintf(buf, cap, "%s", over);
    } else {
#ifdef _WIN32
        char base[900];
        if (!kb_win_known_folder(KB_WIN_ROAMING, base, sizeof base)) return false;
        n = snprintf(buf, cap, "%s/Kirabako", base);
    }
    if (n < 0 || (size_t)n >= cap) return false;
    return kb_platform_mkdirs(buf);
}
#else
        const char *home = getenv("HOME");
        if (!home || !*home) return false;
#ifdef __APPLE__
        n = snprintf(buf, cap, "%s/Library/Application Support/Kirabako", home);
#else
        const char *xdg = getenv("XDG_CONFIG_HOME");
        n = (xdg && *xdg) ? snprintf(buf, cap, "%s/kirabako", xdg) : snprintf(buf, cap, "%s/.config/kirabako", home);
#endif
    }
    if (n < 0 || (size_t)n >= cap) return false;
    if (!(over && *over)) {
        /* The project was called "Project Kawaii" before; move its settings folder over once. */
        char old[1024];
        const char *home = getenv("HOME");
        struct stat st;
#ifdef __APPLE__
        int m = home ? snprintf(old, sizeof old, "%s/Library/Application Support/Project Kawaii", home) : -1;
#else
        const char *xdg = getenv("XDG_CONFIG_HOME");
        int m = (xdg && *xdg) ? snprintf(old, sizeof old, "%s/kawaii", xdg) : home ? snprintf(old, sizeof old, "%s/.config/kawaii", home) : -1;
#endif
        if (m > 0 && (size_t)m < sizeof old && stat(old, &st) == 0 && S_ISDIR(st.st_mode) && stat(buf, &st) != 0)
            (void)rename(old, buf);
    }
    return kb_platform_mkdirs(buf);
}
#endif

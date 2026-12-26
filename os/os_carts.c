/* Kirabako OS — finding cartridges (see os_carts.h). */
#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE
#include "os_carts.h"
#include "os.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

bool os_probe_cartridge(const char *path, os_found_cart *out) {
    memset(out, 0, sizeof *out);
    snprintf(out->path, sizeof out->path, "%s", path);
    kb_cart_result r;
    kb_cart *c = kb_cart_open(path, &r, out->reason, sizeof out->reason);
    out->status = r;
    if (!c) return false;
    out->info = *kb_cart_info(c);
    out->has_icon = kb_cart_icon16(c, out->icon_rows);
    os_found_moved(out, 1);
    if (r == KB_CART_OK) out->reason[0] = '\0';
    kb_cart_close(c);
    return true;
}

void os_found_moved(os_found_cart *list, int n) {
    for (int k = 0; k < n; k++)
        for (int i = 0; i < 16; i++) list[k].icon[i] = list[k].icon_rows[i];
}

int os_version_cmp(const char *a, const char *b) {
    while (*a || *b) {
        long x = 0, y = 0;
        while (*a >= '0' && *a <= '9') { if (x < 100000000) x = x * 10 + (*a - '0'); a++; }
        while (*b >= '0' && *b <= '9') { if (y < 100000000) y = y * 10 + (*b - '0'); b++; }
        if (x != y) return x > y ? 1 : -1;
        while (*a && (*a < '0' || *a > '9')) a++;
        while (*b && (*b < '0' || *b > '9')) b++;
    }
    return 0;
}

static int cmp_found(const void *a, const void *b) {
    const os_found_cart *x = a, *y = b;
    for (const char *p = x->info.name, *q = y->info.name; *p || *q; p++, q++) {
        int d = tolower((unsigned char)*p) - tolower((unsigned char)*q);
        if (d) return d;
    }
    return strcmp(x->path, y->path);
}

/* a cartridge that is left out is named in the log, with the reason: whoever made it needs both */
static bool probe_or_say(const char *path, os_found_cart *out) {
    if (os_probe_cartridge(path, out)) return true;
    const char *file = strrchr(path, '/');
    kb_log(KB_LOG_WARN, "%.60s: %.90s", file ? file + 1 : path, out->reason);
    return false;
}

static int scan_children(const char *dir, os_found_cart *out, int max, int *broken) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) && n < max) {
        if (e->d_name[0] == '.') continue;
        char p[PATH_MAX];
        if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
        if (!kb_cart_candidate(p)) continue;
        if (probe_or_say(p, &out[n])) n++;
        else if (broken) (*broken)++;
    }
    if (n == max && (e = readdir(d))) kb_log(KB_LOG_WARN, "%s: more than %d cartridges, the rest is left out", dir, max);
    closedir(d);
    qsort(out, (size_t)n, sizeof *out, cmp_found);
    os_found_moved(out, n);
    return n;
}

int os_scan_cartridges(const char *dir, os_found_cart *out, int max, int *broken) {
    if (broken) *broken = 0;
    if (!dir || !dir[0] || max <= 0) return 0;
    if (kb_cart_candidate(dir)) {
        if (probe_or_say(dir, &out[0])) return 1;
        if (broken) (*broken)++;
        return 0;
    }
    int n = scan_children(dir, out, max, broken);
    if (n == 0) {
        char sub[PATH_MAX];
        if (snprintf(sub, sizeof sub, "%s/kirabako", dir) < (int)sizeof sub) n = scan_children(sub, out, max, broken);
    }
    return n;
}

/* A card pulled out without ejecting can leave its mount point behind: the folder still exists, but reading
 * it fails with an I/O or "no such device" error. That counts as no card, not as a broken one. */
static bool gone_errno(int e) { return e == EIO || e == ENXIO || e == ENODEV || e == ENOENT || e == ENOTCONN || e == ESTALE; }

bool os_card_present_at(const char *root) {
    struct stat st;
    if (!root || !root[0] || stat(root, &st) != 0) return false;
    if (S_ISREG(st.st_mode)) return true;
    if (!S_ISDIR(st.st_mode)) return false;
    DIR *d = opendir(root);
    if (!d) return !gone_errno(errno);   /* exists but unreadable (permissions): present, the scan reports it */
    bool any = false;
    struct dirent *e;
    errno = 0;
    while (!any && (e = readdir(d)))
        if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) any = true;
    bool failed = !any && errno != 0 && gone_errno(errno);
    closedir(d);
    return any && !failed;
}

static bool is_mountpoint(const char *p) {
    struct stat a, b;
    char parent[PATH_MAX];
    if (stat(p, &a) != 0 || !S_ISDIR(a.st_mode)) return false;
    if (snprintf(parent, sizeof parent, "%s/..", p) >= (int)sizeof parent) return false;
    return stat(parent, &b) == 0 && a.st_dev != b.st_dev;
}

bool os_card_resolve(const char *dirs, char *out, size_t cap) {
    if (!dirs) return false;
    const char *p = dirs;
    while (*p) {
        const char *e = strchr(p, OS_LIST_SEP);
        size_t n = e ? (size_t)(e - p) : strlen(p);
        char one[PATH_MAX];
        if (n > 0 && n < sizeof one) {
            memcpy(one, p, n);
            one[n] = '\0';
            if (n >= 2 && !strcmp(one + n - 2, "/*")) {
                one[n - 2] = '\0';
                DIR *d = opendir(one);
                if (d) {
                    struct dirent *de;
                    char best[PATH_MAX] = "";
                    while ((de = readdir(d))) {
                        if (de->d_name[0] == '.') continue;
                        char sub[PATH_MAX];
                        if (snprintf(sub, sizeof sub, "%s/%s", one, de->d_name) >= (int)sizeof sub) continue;
                        if (is_mountpoint(sub) && os_card_present_at(sub) && (!best[0] || strcmp(sub, best) < 0))
                            snprintf(best, sizeof best, "%s", sub);
                    }
                    closedir(d);
                    if (best[0]) { snprintf(out, cap, "%s", best); return true; }
                }
            } else if (os_card_present_at(one)) {
                snprintf(out, cap, "%s", one);
                return true;
            }
        }
        if (!e) break;
        p = e + 1;
    }
    return false;
}

bool os_card_fs_supported(const char *root, char *fstype, size_t cap) {
    if (fstype && cap) fstype[0] = '\0';
    FILE *f = fopen("/proc/mounts", "r");
    if (!f) return true;   /* not Linux, or no /proc: nothing to check */
    char line[1024], best_mnt[4096] = "", best_type[32] = "";
    size_t best_len = 0;
    while (fgets(line, sizeof line, f)) {
        char dev[256], mnt[4096], type[32];   /* as sscanf is told; PATH_MAX is smaller on a Mac */
        if (sscanf(line, "%255s %4095s %31s", dev, mnt, type) != 3) continue;
        size_t ml = strlen(mnt);
        bool prefix = !strncmp(root, mnt, ml) && (root[ml] == '/' || root[ml] == '\0' || (ml == 1 && mnt[0] == '/'));
        if (prefix && ml >= best_len) { best_len = ml; snprintf(best_mnt, sizeof best_mnt, "%s", mnt); snprintf(best_type, sizeof best_type, "%s", type); }
    }
    fclose(f);
    if (fstype && cap) snprintf(fstype, cap, "%s", best_type);
    if (!best_mnt[0] || !strcmp(best_mnt, "/")) return true;   /* a plain folder, not a separate card */
    static const char *const ok[] = { "vfat", "exfat", "ext2", "ext3", "ext4", "ntfs", "ntfs3", "fuseblk", "btrfs", "f2fs", "tmpfs", "overlay", "apfs", "hfs",
        "xfs", "zfs", "fuse", "virtiofs", "9p", "nfs", "nfs4", "cifs", "smb3", NULL };   /* the second line: disks and shared folders of a developer's computer */
    for (int i = 0; ok[i]; i++) if (!strcmp(best_type, ok[i])) return true;
    return false;
}

/* Kirabako OS — finding cartridges: the SD-card slot and installed software.
 *
 * The slot watches one folder (a mounted card, or a folder/.kbx chosen as a "virtual card" in the
 * simulator). Installed software lives in the games folders on the system card and appears in the
 * Library. Scanning only reads manifests and icons; nothing is ever run without the user's say-so. */
#ifndef KIRABAKO_OS_CARTS_H
#define KIRABAKO_OS_CARTS_H

#include "os_library.h"
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define OS_SLOT_MAX_CARTS  512
#define OS_INSTALLED_MAX   512

typedef struct os_found_cart {
    char             path[PATH_MAX];
    kb_cart_manifest info;
    kb_cart_result   status;          /* OK or UNSUPPORTED (others are not listed) */
    char             reason[96];      /* why it is unsupported */
    bool             has_icon;
    char             icon_rows[16][17];
    const char      *icon[16];        /* points into icon_rows (usable as os_item.icon) */
} os_found_cart;

/* Scan a folder for cartridges: the folder itself if it is one, else its entries, else a "kirabako"
 * subfolder. Broken cartridges are counted in *broken (optional), named in the log with the reason, and skipped.
 * Returns how many found, in alphabetical order. */
int  os_scan_cartridges(const char *dir, os_found_cart *out, int max, int *broken);
/* Read one cartridge's manifest + icon. false if it is not a usable cartridge (reason set). */
bool os_probe_cartridge(const char *path, os_found_cart *out);
/* Entries were moved inside their list: their icon pointers follow them. */
void os_found_moved(os_found_cart *list, int n);
/* "1.10.0" is newer than "1.9": > 0 when a is newer than b, 0 when they are the same. */
int  os_version_cmp(const char *a, const char *b);

/* Is there a card at root (an existing folder with something in it, or a cartridge file)? */
bool os_card_present_at(const char *root);
/* Pick the card folder from a ':'-separated list; an entry ending in a slash and a star (like
 * /media/<star>) means "the first mounted, non-empty subfolder". Returns false when none has a card. */
bool os_card_resolve(const char *dirs, char *out, size_t cap);
/* Linux: is the card's file system one the console reads (FAT32, exFAT, ext4...)? true when unknown. */
bool os_card_fs_supported(const char *root, char *fstype, size_t cap);

#endif

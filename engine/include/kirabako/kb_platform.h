/* Kirabako — small OS services (memory usage, per-user config directory). */
#ifndef KIRABAKO_KW_PLATFORM_H
#define KIRABAKO_KW_PLATFORM_H

#include "kb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Resident memory of this process in KiB, or -1 if unavailable. */
long kb_platform_rss_kb(void);
/* The machine's memory in KiB, as installed (macOS reports it exactly; on Linux the kernel's total, which leaves
 * out memory kept for the GPU and the kernel, is rounded up to a whole 256 MiB), or -1 if unavailable. */
long kb_platform_total_kb(void);
/* "8.4 MB of 1 GB" (used, total); "8.4 MB" if the total is unknown; "unknown" if both are. */
void kb_platform_format_memory(long used_kb, long total_kb, char *buf, size_t cap);
/* Per-user settings directory, created if missing:
 *   macOS: ~/Library/Application Support/Kirabako
 *   Linux: $XDG_CONFIG_HOME/kirabako or ~/.config/kirabako
 * Settings left in the pre-rename folder ("Project Kawaii" / "kawaii") are moved over once.
 * Override with $KIRABAKO_CONFIG_DIR. Returns false if it cannot be determined/created. */
bool kb_platform_config_dir(char *buf, size_t cap);
/* First in main(): on Windows, the arguments as UTF-8 (paths are UTF-8 everywhere in Kirabako). Nothing elsewhere. */
void kb_platform_args(int *argc, char ***argv);
/* mkdir -p. Returns false on failure. */
bool kb_platform_mkdirs(const char *path);
bool kb_platform_file_exists(const char *path);

#ifdef __cplusplus
}
#endif
#endif

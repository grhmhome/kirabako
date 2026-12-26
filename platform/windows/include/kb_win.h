/* Kirabako on Windows (x86_64, MinGW-w64). CMake puts this header in front of every one of our C files there
 * (-include kb_win.h), so the engine, the tools and the Studio stay the same source on every system:
 *
 *   - paths are UTF-8 everywhere (Windows' own functions take UTF-16), with '/' or '\' between folders;
 *   - files are opened as bytes, never as "text" with changed line ends, and may be renamed or deleted while open;
 *   - renaming replaces a file that is there, as on macOS and Linux;
 *   - HOME and TMPDIR have an answer (the user's folder, and the folder for temporary files).
 *
 * The functions are in platform/windows/kb_win.c. Third-party code is built without this header. */
#ifndef KB_WIN_H
#define KB_WIN_H
#ifdef _WIN32
#include <direct.h>
#include <dirent.h>
#include <errno.h>
#include <io.h>
#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef ESTALE
#define ESTALE 116
#endif

#undef PATH_MAX
#define PATH_MAX 4096

#ifndef S_IFLNK
#define S_IFLNK 0xA000
#endif
#undef S_ISLNK
#define S_ISLNK(m) (((m) & S_IFMT) == S_IFLNK)

FILE  *kb_win_fopen(const char *path, const char *mode);
int    kb_win_stat(const char *path, struct stat *st);
int    kb_win_lstat(const char *path, struct stat *st);      /* a link or junction is S_IFLNK */
int    kb_win_fstat(int fd, struct stat *st);
int    kb_win_mkdir(const char *path);
int    kb_win_rmdir(const char *path);
int    kb_win_remove(const char *path);                      /* a file, an empty folder, or a link itself */
int    kb_win_rename(const char *from, const char *to);
int    kb_win_access(const char *path, int mode);
int    kb_win_chmod(const char *path, int mode);
char  *kb_win_realpath(const char *path, char *out);         /* out: PATH_MAX bytes; "C:/Users/..." as it is on the disk */
int    kb_win_symlink(const char *to, const char *path);    /* needs Windows' developer mode */
char  *kb_win_mkdtemp(char *tmpl);
char  *kb_win_getenv(const char *name);
int    kb_win_setenv(const char *name, const char *value, int overwrite);
char  *kb_win_strrchr(const char *s, int c);                 /* looking for '/' finds '\' too */
int    kb_win_fsync(int fd);
int    kb_win_timespec_get(struct timespec *ts, int base);
FILE  *kb_win_popen(const char *cmd, const char *mode);
int    kb_win_pclose(FILE *f);
int    kb_win_system(const char *cmd);

typedef struct kb_win_dir kb_win_dir;
struct kb_win_dirent { char d_name[1024]; };
kb_win_dir           *kb_win_opendir(const char *path);
struct kb_win_dirent *kb_win_readdir(kb_win_dir *d);
int                   kb_win_closedir(kb_win_dir *d);

/* ---- for the few places that are different on Windows ---- */
void kb_win_main(int *argc, char ***argv);                   /* the arguments as UTF-8, and a console that shows UTF-8 */
void kb_win_slashes(char *path);                             /* '\' to '/' */
bool kb_win_exe_path(char *out, size_t cap);
typedef enum { KB_WIN_ROAMING, KB_WIN_DOCUMENTS, KB_WIN_PICTURES } kb_win_folder;
bool kb_win_known_folder(kb_win_folder which, char *out, size_t cap);
long kb_win_rss_kb(void);
long kb_win_total_kb(void);
bool kb_win_start(const char *exe, const char *const *args); /* starts a program without waiting (args: NULL ends) */
bool kb_win_reveal(const char *path);                        /* shows a file in Explorer */
void kb_win_message(const char *title, const char *text);    /* an error, for a program without a console */
bool kb_win_has_console(void);
/* the drives a cartridge could be copied to: every one but the Windows drive. The path ("E:"), and its name. */
int  kb_win_drives(char path[][8], char name[][128], int max);
bool kb_win_drive_fs(const char *path, char *out, size_t cap); /* the kind of file system: "exFAT" */

#ifndef KB_WIN_IMPL
#define fopen(p, m)         kb_win_fopen(p, m)
#define stat(p, s)          kb_win_stat(p, s)
#define lstat(p, s)         kb_win_lstat(p, s)
#undef fstat
#define fstat(f, s)         kb_win_fstat(f, s)
#define mkdir(p, m)         kb_win_mkdir(p)
#define rmdir(p)            kb_win_rmdir(p)
#define remove(p)           kb_win_remove(p)
#define unlink(p)           kb_win_remove(p)
#define rename(a, b)        kb_win_rename(a, b)
#define access(p, m)        kb_win_access(p, m)
#define chmod(p, m)         kb_win_chmod(p, m)
#define realpath(p, o)      kb_win_realpath(p, o)
#define symlink(a, b)       kb_win_symlink(a, b)
#define mkdtemp(t)          kb_win_mkdtemp(t)
#define getenv(n)           kb_win_getenv(n)
#define setenv(n, v, o)     kb_win_setenv(n, v, o)
#define unsetenv(n)         kb_win_setenv(n, "", 1)
#undef strrchr
#define strrchr(s, c)       kb_win_strrchr(s, c)
#define sync()              ((void)0)
#define fsync(f)            kb_win_fsync(f)
#undef timespec_get
#define timespec_get(t, b)  kb_win_timespec_get(t, b)
#ifndef TIME_UTC
#define TIME_UTC 1
#endif
#undef popen
#undef pclose
#define popen(c, m)         kb_win_popen(c, m)
#define pclose(f)           kb_win_pclose(f)
#define system(c)           kb_win_system(c)
#undef opendir
#undef readdir
#undef closedir
#define DIR                 kb_win_dir
#define dirent              kb_win_dirent
#define opendir(p)          kb_win_opendir(p)
#define readdir(d)          kb_win_readdir(d)
#define closedir(d)         kb_win_closedir(d)
#ifndef X_OK
#define X_OK 1
#endif
#endif
#endif /* _WIN32 */
#endif

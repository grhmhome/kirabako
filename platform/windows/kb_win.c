/* Kirabako on Windows: files, folders, programs (see include/kb_win.h). Windows 10 or later, x86_64. */
#define KB_WIN_IMPL
#define COBJMACROS
#include "kb_win.h"
#include <windows.h>
#include <errno.h>
#include <fcntl.h>
#include <psapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wchar.h>
#include "dlfcn.h"

#define WPATH 4096

/* ------------------------------------------------------------------ names */
static bool wide(const char *s, wchar_t *out, int cap) {
    if (!s) { errno = EINVAL; return false; }
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap) <= 0) { errno = ENAMETOOLONG; return false; }
    return true;
}
static bool narrow(const wchar_t *s, char *out, size_t cap) {
    return WideCharToMultiByte(CP_UTF8, 0, s, -1, out, (int)cap, NULL, NULL) > 0;
}
/* a path as Windows wants it: '\', no '\' at the end (but "C:\" keeps it, and "C:" gets one: the drive's top, not
 * the folder last used on it) */
static bool wpath(const char *s, wchar_t *out) {
    if (!wide(s, out, WPATH - 2)) return false;
    size_t n = wcslen(out);
    if (!n) { errno = ENOENT; return false; }
    for (size_t i = 0; i < n; i++) if (out[i] == L'/') out[i] = L'\\';
    while (n > 1 && out[n - 1] == L'\\' && out[n - 2] != L':') out[--n] = 0;
    if (n == 2 && out[1] == L':') { out[2] = L'\\'; out[3] = 0; }
    return true;
}
static int fail(void) {
    switch (GetLastError()) {
    case ERROR_FILE_NOT_FOUND: case ERROR_PATH_NOT_FOUND: case ERROR_INVALID_DRIVE: case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME: case ERROR_BAD_NETPATH: case ERROR_BAD_NET_NAME: case ERROR_NOT_READY: errno = ENOENT; break;
    case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: errno = EEXIST; break;
    case ERROR_DIR_NOT_EMPTY: errno = ENOTEMPTY; break;
    case ERROR_DISK_FULL: case ERROR_HANDLE_DISK_FULL: errno = ENOSPC; break;
    case ERROR_WRITE_PROTECT: errno = EROFS; break;
    case ERROR_FILENAME_EXCED_RANGE: errno = ENAMETOOLONG; break;
    default: errno = EACCES; break;
    }
    return -1;
}
/* virus scanners and Explorer hold new files for a moment: worth another try */
static bool busy(DWORD e) { return e == ERROR_SHARING_VIOLATION || e == ERROR_ACCESS_DENIED || e == ERROR_LOCK_VIOLATION; }

void kb_win_slashes(char *p) { for (; p && *p; p++) if (*p == '\\') *p = '/'; }

char *kb_win_strrchr(const char *s, int c) {
    char *a = (strrchr)(s, c);
    if (c != '/') return a;
    char *b = (strrchr)(s, '\\');
    return !a || (b && b > a) ? b : a;
}

/* ------------------------------------------------------------------ files */
FILE *kb_win_fopen(const char *path, const char *mode) {
    wchar_t w[WPATH];
    if (!wpath(path, w)) return NULL;
    bool plus = strchr(mode, '+') != NULL;
    DWORD acc, how;
    int fl;
    if (mode[0] == 'r') { acc = GENERIC_READ | (plus ? GENERIC_WRITE : 0); how = OPEN_EXISTING; fl = plus ? _O_RDWR : _O_RDONLY; }
    else if (mode[0] == 'w') { acc = GENERIC_WRITE | (plus ? GENERIC_READ : 0); how = CREATE_ALWAYS; fl = plus ? _O_RDWR : _O_WRONLY; }
    else { acc = FILE_APPEND_DATA | SYNCHRONIZE | (plus ? GENERIC_READ : 0); how = OPEN_ALWAYS; fl = (plus ? _O_RDWR : _O_WRONLY) | _O_APPEND; }
    HANDLE h = INVALID_HANDLE_VALUE;
    for (int t = 0; t < 10; t++) {
        h = CreateFileW(w, acc, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, how, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE || GetLastError() != ERROR_SHARING_VIOLATION) break;
        Sleep(20);
    }
    if (h == INVALID_HANDLE_VALUE) { fail(); return NULL; }
    int fd = _open_osfhandle((intptr_t)h, fl | _O_BINARY);
    if (fd < 0) { CloseHandle(h); return NULL; }
    char m[4] = { mode[0], 0, 0, 0 };
    if (plus) { m[1] = '+'; m[2] = 'b'; } else m[1] = 'b';
    FILE *f = _fdopen(fd, m);
    if (!f) _close(fd);
    return f;
}

static int info_of(HANDLE h, struct stat *st) {
    BY_HANDLE_FILE_INFORMATION i;
    if (GetFileType(h) != FILE_TYPE_DISK) { memset(st, 0, sizeof *st); st->st_mode = _S_IFCHR; return 0; }
    if (!GetFileInformationByHandle(h, &i)) return fail();
    memset(st, 0, sizeof *st);
    st->st_mode = (unsigned short)((i.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? S_IFDIR : S_IFREG) | 0755);
    st->st_nlink = (short)i.nNumberOfLinks;
    /* st_size has 32 bits here; nothing Kirabako reads may be near that large, so more is just "too large" */
    st->st_size = i.nFileSizeHigh || i.nFileSizeLow > 0x7fffffffu ? 0x7fffffff : (long)i.nFileSizeLow;
    st->st_ino = (_ino_t)(i.nFileIndexLow ^ (i.nFileIndexLow >> 16) ^ i.nFileIndexHigh);
    st->st_dev = i.dwVolumeSerialNumber;
    uint64_t t = ((uint64_t)i.ftLastWriteTime.dwHighDateTime << 32) | i.ftLastWriteTime.dwLowDateTime;
    st->st_mtime = st->st_ctime = st->st_atime = (time_t)((int64_t)(t / 10000000u) - 11644473600LL);
    return 0;
}
int kb_win_fstat(int fd, struct stat *st) {
    HANDLE h = (HANDLE)_get_osfhandle(fd);
    if (h == INVALID_HANDLE_VALUE) { errno = EBADF; return -1; }
    return info_of(h, st);
}
static int stat_path(const wchar_t *w, struct stat *st) {
    HANDLE h = CreateFileW(w, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return fail();
    int r = info_of(h, st);
    CloseHandle(h);
    return r;
}
/* a symbolic link or a junction (not OneDrive's files, which are "reparse points" too) */
static bool is_link(const wchar_t *w) {
    DWORD a = GetFileAttributesW(w);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(w, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return (fd.dwReserved0 & 0x20000000u) != 0;
}
int kb_win_stat(const char *path, struct stat *st) {
    wchar_t w[WPATH];
    return wpath(path, w) ? stat_path(w, st) : -1;
}
int kb_win_lstat(const char *path, struct stat *st) {
    wchar_t w[WPATH];
    if (!wpath(path, w)) return -1;
    if (is_link(w)) { memset(st, 0, sizeof *st); st->st_mode = S_IFLNK | 0755; return 0; }
    return stat_path(w, st);
}
int kb_win_mkdir(const char *path) {
    wchar_t w[WPATH];
    if (!wpath(path, w)) return -1;
    if (CreateDirectoryW(w, NULL)) return 0;
    fail();
    DWORD a = GetFileAttributesW(w);          /* "C:" says "access denied" although it is there */
    if (a != INVALID_FILE_ATTRIBUTES) errno = EEXIST;
    else if (w[0] == L'\\' && w[1] == L'\\' && !wcschr(wcschr(w + 2, L'\\') ? wcschr(w + 2, L'\\') + 1 : L"", L'\\')) errno = EEXIST;   /* \\server\share */
    return -1;
}
int kb_win_rmdir(const char *path) {
    wchar_t w[WPATH];
    if (!wpath(path, w)) return -1;
    for (int t = 0; t < 10; t++) {
        if (RemoveDirectoryW(w)) return 0;
        DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_DIR_NOT_EMPTY) break;
        if (e == ERROR_DIR_NOT_EMPTY && t > 2) break;   /* files just deleted go a moment later */
        Sleep(20);
    }
    return fail();
}
int kb_win_remove(const char *path) {
    wchar_t w[WPATH];
    if (!wpath(path, w)) return -1;
    DWORD a = GetFileAttributesW(w);
    if (a == INVALID_FILE_ATTRIBUTES) return fail();
    if (a & FILE_ATTRIBUTE_DIRECTORY) return RemoveDirectoryW(w) ? 0 : fail();
    if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(w, a & ~(DWORD)FILE_ATTRIBUTE_READONLY);
    for (int t = 0; t < 10; t++) {
        if (DeleteFileW(w)) return 0;
        if (!busy(GetLastError())) break;
        Sleep(20);
    }
    return fail();
}
int kb_win_rename(const char *from, const char *to) {
    wchar_t a[WPATH], b[WPATH];
    if (!wpath(from, a) || !wpath(to, b)) return -1;
    for (int t = 0; t < 15; t++) {
        if (MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return 0;
        if (!busy(GetLastError())) break;
        Sleep(20);
    }
    return fail();
}
int kb_win_access(const char *path, int mode) {
    (void)mode;
    struct stat st;
    return kb_win_stat(path, &st);
}
int kb_win_chmod(const char *path, int mode) { (void)mode; return kb_win_access(path, 0); }

char *kb_win_realpath(const char *path, char *out) {
    wchar_t w[WPATH], r[WPATH];
    if (!wpath(path, w)) return NULL;
    HANDLE h = CreateFileW(w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) { fail(); return NULL; }
    DWORD n = GetFinalPathNameByHandleW(h, r, WPATH, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    CloseHandle(h);
    const wchar_t *from = r;
    if (n == 0 || n >= WPATH) {               /* some drives (RAM disks) cannot say */
        n = GetFullPathNameW(w, WPATH, r, NULL);
        if (n == 0 || n >= WPATH) { fail(); return NULL; }
    } else if (!wcsncmp(r, L"\\\\?\\UNC\\", 8)) { r[6] = L'\\'; from = r + 6; }
    else if (!wcsncmp(r, L"\\\\?\\", 4)) from = r + 4;
    char *o = out ? out : malloc(PATH_MAX);
    if (!o) return NULL;
    if (!narrow(from, o, PATH_MAX)) { if (!out) free(o); errno = ENAMETOOLONG; return NULL; }
    kb_win_slashes(o);
    size_t l = strlen(o);
    if (l > 3 && o[l - 1] == '/') o[l - 1] = 0;
    return o;
}
int kb_win_symlink(const char *to, const char *path) {
    wchar_t a[WPATH], b[WPATH];
    if (!wpath(to, a) || !wpath(path, b)) return -1;
    DWORD at = GetFileAttributesW(a), dir = at != INVALID_FILE_ATTRIBUTES && (at & FILE_ATTRIBUTE_DIRECTORY) ? SYMBOLIC_LINK_FLAG_DIRECTORY : 0;
    return CreateSymbolicLinkW(b, a, dir | 2 /* without being administrator */) ? 0 : fail();
}
char *kb_win_mkdtemp(char *t) {
    static unsigned count;
    size_t n = strlen(t);
    if (n < 6 || strcmp(t + n - 6, "XXXXXX")) { errno = EINVAL; return NULL; }
    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    uint64_t v = (uint64_t)q.QuadPart * 6364136223846793005ull + ((uint64_t)GetCurrentProcessId() << 20) + ++count;
    for (int tries = 0; tries < 200; tries++, v = v * 6364136223846793005ull + 1442695040888963407ull) {
        uint64_t x = v ^ (v >> 31);
        for (int i = 0; i < 6; i++, x /= 36) t[n - 6 + (size_t)i] = "abcdefghijklmnopqrstuvwxyz0123456789"[x % 36];
        if (kb_win_mkdir(t) == 0) return t;
        if (errno != EEXIST) return NULL;
    }
    return NULL;
}
int kb_win_fsync(int fd) { return _commit(fd); }

/* ------------------------------------------------------------------ folders */
struct kb_win_dir { HANDLE h; WIN32_FIND_DATAW fd; bool first; struct kb_win_dirent e; };
kb_win_dir *kb_win_opendir(const char *path) {
    struct stat st;
    if (kb_win_stat(path, &st) != 0) return NULL;
    if (!S_ISDIR(st.st_mode)) { errno = ENOTDIR; return NULL; }
    wchar_t w[WPATH];
    if (!wpath(path, w)) return NULL;
    size_t n = wcslen(w);
    if (n + 3 >= WPATH) { errno = ENAMETOOLONG; return NULL; }
    if (w[n - 1] != L'\\') w[n++] = L'\\';
    w[n++] = L'*';
    w[n] = 0;
    kb_win_dir *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    d->h = FindFirstFileW(w, &d->fd);
    d->first = d->h != INVALID_HANDLE_VALUE;
    if (!d->first && GetLastError() != ERROR_FILE_NOT_FOUND) { fail(); free(d); return NULL; }   /* (an empty drive has no "." either) */
    return d;
}
struct kb_win_dirent *kb_win_readdir(kb_win_dir *d) {
    if (d->h == INVALID_HANDLE_VALUE) return NULL;
    do {
        if (!d->first && !FindNextFileW(d->h, &d->fd)) return NULL;
        d->first = false;
    } while (!narrow(d->fd.cFileName, d->e.d_name, sizeof d->e.d_name));
    return &d->e;
}
int kb_win_closedir(kb_win_dir *d) {
    if (d->h != INVALID_HANDLE_VALUE) FindClose(d->h);
    free(d);
    return 0;
}

/* ------------------------------------------------------------------ settings, time */
/* each name's value is kept until it is asked for again, as getenv does */
char *kb_win_getenv(const char *name) {
    static struct { char name[64]; char *value; } keep[48];
    static int nkeep;
    wchar_t wn[128], *wv = NULL;
    if (!wide(name, wn, 128)) return NULL;
    DWORD n = GetEnvironmentVariableW(wn, NULL, 0);
    char fallback[PATH_MAX] = "", *v = NULL;
    if (n > 1) {
        wv = malloc(n * sizeof *wv);
        if (!wv || GetEnvironmentVariableW(wn, wv, n) >= n) { free(wv); return NULL; }
        int len = WideCharToMultiByte(CP_UTF8, 0, wv, -1, NULL, 0, NULL, NULL);
        v = len > 0 ? malloc((size_t)len) : NULL;
        if (v) WideCharToMultiByte(CP_UTF8, 0, wv, -1, v, len, NULL, NULL);
        free(wv);
    } else if (!strcmp(name, "HOME")) {
        const char *p = kb_win_getenv("USERPROFILE");
        if (p) snprintf(fallback, sizeof fallback, "%s", p);
    } else if (!strcmp(name, "TMPDIR")) {
        wchar_t w[WPATH];
        DWORD k = GetTempPathW(WPATH, w);
        if (k > 0 && k < WPATH) narrow(w, fallback, sizeof fallback);
        size_t l = strlen(fallback);
        if (l > 3 && fallback[l - 1] == '\\') fallback[l - 1] = 0;
    }
    if (!v && fallback[0]) v = _strdup(fallback);
    if (!v) return NULL;
    if (!strcmp(name, "HOME") || !strcmp(name, "TMPDIR") || !strcmp(name, "USERPROFILE") || !strncmp(name, "KIRABAKO_", 9)) kb_win_slashes(v);
    int i = 0;
    while (i < nkeep && strcmp(keep[i].name, name)) i++;
    if (i == nkeep) {
        if (nkeep == (int)(sizeof keep / sizeof *keep)) i = 0;
        else nkeep++;
        snprintf(keep[i].name, sizeof keep[i].name, "%s", name);
    }
    if (keep[i].value && !strcmp(keep[i].value, v)) { free(v); return keep[i].value; }   /* callers hold on to it */
    keep[i].value = v;                                                                  /* (the old one stays valid) */
    return v;
}
int kb_win_setenv(const char *name, const char *value, int overwrite) {
    wchar_t n[128], v[WPATH * 2];
    if (!overwrite && kb_win_getenv(name)) return 0;
    if (!wide(name, n, 128) || !wide(value, v, WPATH * 2)) return -1;
    return SetEnvironmentVariableW(n, value[0] ? v : NULL) || !value[0] ? 0 : -1;
}
int kb_win_timespec_get(struct timespec *ts, int base) {
    FILETIME ft;
    GetSystemTimePreciseAsFileTime(&ft);
    uint64_t t = (((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime) - 116444736000000000ull;
    ts->tv_sec = (time_t)(t / 10000000u);
    ts->tv_nsec = (long)(t % 10000000u) * 100;
    return base;
}

/* ------------------------------------------------------------------ this program and this computer */
void kb_win_main(int *argc, char ***argv) {
    int n = 0;
    wchar_t **w = CommandLineToArgvW(GetCommandLineW(), &n);
    char **a = w ? calloc((size_t)n + 1, sizeof *a) : NULL;
    if (a) {
        bool ok = true;
        for (int i = 0; i < n && ok; i++) {
            int len = WideCharToMultiByte(CP_UTF8, 0, w[i], -1, NULL, 0, NULL, NULL);
            a[i] = len > 0 ? malloc((size_t)len) : NULL;
            ok = a[i] && WideCharToMultiByte(CP_UTF8, 0, w[i], -1, a[i], len, NULL, NULL) > 0;
        }
        if (ok) { *argc = n; *argv = a; }
    }
    if (w) LocalFree(w);
    SetConsoleOutputCP(CP_UTF8);
}
bool kb_win_exe_path(char *out, size_t cap) {
    wchar_t w[WPATH];
    DWORD n = GetModuleFileNameW(NULL, w, WPATH);
    if (n == 0 || n >= WPATH || !narrow(w, out, cap)) return false;
    kb_win_slashes(out);
    return true;
}
bool kb_win_known_folder(kb_win_folder which, char *out, size_t cap) {
    static const KNOWNFOLDERID roaming = { 0x3EB685DB, 0x65F9, 0x4CF6, { 0xA0, 0x3A, 0xE3, 0xEF, 0x65, 0x72, 0x9F, 0x3D } },
                               documents = { 0xFDD39AD0, 0x238F, 0x46AF, { 0xAD, 0xB4, 0x6C, 0x85, 0x48, 0x03, 0x69, 0xC7 } },
                               pictures = { 0x33E28130, 0x4E1E, 0x4676, { 0x83, 0x5A, 0x98, 0x39, 0x5C, 0x3B, 0xC3, 0xBB } };
    PWSTR w = NULL;
    bool ok = SHGetKnownFolderPath(which == KB_WIN_ROAMING ? &roaming : which == KB_WIN_DOCUMENTS ? &documents : &pictures, 0, NULL, &w) == S_OK &&
              narrow(w, out, cap);
    CoTaskMemFree(w);
    if (ok) kb_win_slashes(out);
    return ok;
}
long kb_win_rss_kb(void) {
    PROCESS_MEMORY_COUNTERS m;
    return GetProcessMemoryInfo(GetCurrentProcess(), &m, sizeof m) ? (long)(m.WorkingSetSize / 1024) : -1;
}
long kb_win_total_kb(void) {
    ULONGLONG kb = 0;
    return GetPhysicallyInstalledSystemMemory(&kb) && kb ? (long)kb : -1;
}

/* ------------------------------------------------------------------ other programs */
/* one argument, quoted the way CommandLineToArgvW reads it back */
static bool add_arg(wchar_t *cmd, size_t cap, size_t *n, const wchar_t *a) {
#define PUT(c) do { if (*n + 1 >= cap) return false; cmd[(*n)++] = (c); cmd[*n] = 0; } while (0)
    if (*n) PUT(L' ');
    PUT(L'"');
    for (;; a++) {
        size_t bs = 0;
        while (*a == L'\\') { a++; bs++; }
        if (!*a || *a == L'"') bs *= 2;
        if (*a == L'"') bs++;
        while (bs--) PUT(L'\\');
        if (!*a) break;
        PUT(*a);
    }
    PUT(L'"');
#undef PUT
    return true;
}
bool kb_win_start(const char *exe, const char *const *args) {
    enum { CAP = 32000 };
    wchar_t we[WPATH], wa[WPATH], *cmd = malloc(CAP * sizeof *cmd);
    size_t n = 0;
    bool ok = cmd && wpath(exe, we) && add_arg(cmd, CAP, &n, we);
    for (int i = 0; ok && args && args[i]; i++) ok = wide(args[i], wa, WPATH) && add_arg(cmd, CAP, &n, wa);
    STARTUPINFOW si = { .cb = sizeof si };
    PROCESS_INFORMATION pi;
    /* no black console window behind a game; its messages go where ours go, if anywhere */
    ok = ok && CreateProcessW(we, cmd, NULL, NULL, FALSE, kb_win_has_console() ? 0 : CREATE_NO_WINDOW, NULL, NULL, &si, &pi);
    free(cmd);
    if (ok) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    return ok;
}
bool kb_win_reveal(const char *path) {
    wchar_t w[WPATH];
    char full[PATH_MAX];
    if (!kb_win_realpath(path, full) || !wpath(full, w)) return false;
    HRESULT co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    PIDLIST_ABSOLUTE id = ILCreateFromPathW(w);
    bool ok = id && SHOpenFolderAndSelectItems(id, 0, NULL, 0) == S_OK;
    if (id) ILFree(id);
    if (SUCCEEDED(co)) CoUninitialize();
    return ok;
}
bool kb_win_has_console(void) { return GetConsoleWindow() != NULL; }
void kb_win_message(const char *title, const char *text) {
    wchar_t t[200], m[WPATH];
    if (wide(title, t, 200) && wide(text, m, WPATH)) MessageBoxW(NULL, m, t, MB_OK | MB_ICONERROR);
}
/* the console's own commands (brightness, power) only exist on a handheld; the tests run a few programs */
FILE *kb_win_popen(const char *cmd, const char *mode) { (void)cmd; (void)mode; errno = ENOSYS; return NULL; }
int kb_win_pclose(FILE *f) { (void)f; return -1; }
int kb_win_system(const char *cmd) {
    wchar_t w[WPATH];
    return wide(cmd, w, WPATH) ? _wsystem(w) : -1;
}

/* ------------------------------------------------------------------ drives */
int kb_win_drives(char path[][8], char name[][128], int max) {
    wchar_t win[MAX_PATH] = L"C:";
    GetWindowsDirectoryW(win, MAX_PATH);
    DWORD have = GetLogicalDrives();
    UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);       /* an empty card reader must not open a message box */
    int n = 0;
    for (int i = 0; i < 26 && n < max; i++) {
        if (!(have & (1u << i)) || towupper(win[0]) == L'A' + i) continue;
        wchar_t root[4] = { (wchar_t)(L'A' + i), L':', L'\\', 0 }, label[64] = L"";
        UINT kind = GetDriveTypeW(root);
        if (kind != DRIVE_REMOVABLE && kind != DRIVE_FIXED) continue;
        DWORD flags = 0;
        if (!GetVolumeInformationW(root, label, 64, NULL, NULL, &flags, NULL, 0) || (flags & FILE_READ_ONLY_VOLUME)) continue;
        char l[128] = "";
        narrow(label, l, sizeof l);
        snprintf(path[n], 8, "%c:", 'A' + i);
        snprintf(name[n], 128, "%.100s", l[0] ? l : path[n]);
        n++;
    }
    SetErrorMode(old);
    return n;
}
bool kb_win_drive_fs(const char *path, char *out, size_t cap) {
    wchar_t w[WPATH], root[MAX_PATH], fs[32] = L"";
    UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);
    bool ok = wpath(path, w) && GetVolumePathNameW(w, root, MAX_PATH) && GetVolumeInformationW(root, NULL, 0, NULL, NULL, NULL, fs, 32) && narrow(fs, out, cap);
    SetErrorMode(old);
    return ok;
}

/* ------------------------------------------------------------------ native cartridges */
static char dl_error[300];
void *dlopen(const char *path, int flags) {
    (void)flags;
    wchar_t w[WPATH];
    UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);
    HMODULE h = wpath(path, w) ? LoadLibraryExW(w, NULL, 0) : NULL;
    DWORD e = GetLastError();
    SetErrorMode(old);
    if (!h) {
        if (e == ERROR_MOD_NOT_FOUND) snprintf(dl_error, sizeof dl_error, "it needs a DLL that is not on this computer (link it with -static)");
        else snprintf(dl_error, sizeof dl_error, "Windows error %lu", (unsigned long)e);
    }
    return h;
}
void *dlsym(void *h, const char *name) {
    union { FARPROC f; void *p; } u;
    u.f = GetProcAddress((HMODULE)h, name);
    return u.p;
}
int dlclose(void *h) { return FreeLibrary((HMODULE)h) ? 0 : -1; }
char *dlerror(void) { return dl_error; }

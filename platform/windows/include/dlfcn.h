/* dlopen for native cartridges on Windows (see platform/windows/kb_win.c) */
#ifndef KB_WIN_DLFCN_H
#define KB_WIN_DLFCN_H
#define RTLD_NOW 0
#define RTLD_LOCAL 0
void *dlopen(const char *path, int flags);
void *dlsym(void *handle, const char *name);
int   dlclose(void *handle);
char *dlerror(void);
#endif

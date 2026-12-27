/* Kirabako runtime — loading cartridge assets and save data. */
#define _DEFAULT_SOURCE
#include "kb_runtime_internal.h"
#include "kirabako/kb_song.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define SETERR(...) do { if (err && errlen) snprintf(err, errlen, __VA_ARGS__); } while (0)

kb_surface *kb_rt_load_image(kb_cart *cart, const char *path, char *err, size_t errlen) {
    uint8_t *d;
    size_t n;
    if (!kb_cart_read(cart, path, &d, &n, err, errlen)) return NULL;
    kb_surface *s = kb_image_from_png(d, n, err, errlen);
    free(d);
    return s;
}

kb_sound *kb_rt_load_sound(kb_cart *cart, const char *path, char *err, size_t errlen) {
    uint8_t *d;
    size_t n;
    if (!kb_cart_read(cart, path, &d, &n, err, errlen)) return NULL;
    kb_sound *s = kb_sound_load_mem(d, n, err, errlen);
    free(d);
    return s;
}

static kb_sound *song_sample(void *ud, const char *path, char *err, size_t errlen) { return kb_rt_load_sound((kb_cart *)ud, path, err, errlen); }

kb_song *kb_rt_load_song(kb_cart *cart, const char *path, char *err, size_t errlen) {
    uint8_t *d;
    size_t n;
    if (!kb_cart_read(cart, path, &d, &n, err, errlen)) return NULL;
    kb_song *s = kb_song_load_json((const char *)d, n, song_sample, cart, err, errlen);
    free(d);
    return s;
}

kb_tilemap *kb_rt_load_map(kb_cart *cart, const char *path, int tw, int th, char *err, size_t errlen) {
    uint8_t *d;
    size_t n;
    if (!kb_cart_read(cart, path, &d, &n, err, errlen)) return NULL;
    kb_tilemap *m = kb_tilemap_load_csv((const char *)d, n, tw, th, err, errlen);
    free(d);
    return m;
}

static bool save_path(const char *dir, const char *id, char *out, size_t cap) {
    if (!dir || !dir[0] || !id || !id[0]) return false;
    for (const char *c = id; *c; c++)   /* ids were validated by the manifest parser; check again here */
        if (!((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '.' || *c == '-' || *c == '_')) return false;
    if (id[0] == '.') return false;
    int w = snprintf(out, cap, "%s/%s.sav", dir, id);
    return w > 0 && (size_t)w < cap;
}

/* ---- saving without stopping the game ----
 * Getting a file safely onto a memory card (fsync) takes a tenth of a second or more: far too long for the frame that
 * calls kb.save(). So the file is written here, where an error can still be told to the game, and waiting for the card
 * is done by a thread. Only then does the new file take the old one's place: with the power gone at any moment, one of
 * the two is there, whole. A save that comes while the last one is still on its way waits its turn in memory (only the
 * newest one does), and reading gives what was saved last, on the card or not. */
typedef struct { char path[1024]; char *data; size_t len; } save_job;
static struct {
    pthread_mutex_t m;
    bool     have_thread, busy;   /* have_thread: to be joined; busy: it has not finished yet */
    save_job now, next;           /* being written; waiting (data == NULL: none) */
    bool     failed;              /* the last one could not be put on the card */
    bool     lost;                /* so was the newest save, for whatever reason (main thread only) */
    pthread_t th;
} SV = { .m = PTHREAD_MUTEX_INITIALIZER };

static FILE *save_write(const save_job *j, char *err, size_t errlen) {   /* everything but waiting for the card */
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", j->path);
    FILE *f = fopen(tmp, "wb");
    if (!f) { SETERR("%s", strerror(errno)); return NULL; }
    bool ok = fwrite(j->data, 1, j->len, f) == j->len;
    if (fflush(f) != 0) ok = false;
    if (ok) return f;
    fclose(f);
    remove(tmp);
    SETERR("write failed");
    return NULL;
}

static bool save_settle(const save_job *j, FILE *f) {
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", j->path);
    bool ok = fsync(fileno(f)) == 0 || errno == EINVAL || errno == ENOSYS || errno == ENOTSUP;   /* a file system without it */
    if (fclose(f) != 0) ok = false;
    if (ok && rename(tmp, j->path) == 0) return true;
    remove(tmp);
    return false;
}

static void *save_main(void *u) {
    FILE *f = (FILE *)u;
    for (;;) {
        bool ok = f && save_settle(&SV.now, f);   /* nobody else changes `now` while busy */
        pthread_mutex_lock(&SV.m);
        SV.failed = !ok;   /* the newest one counts */
        free(SV.now.data);
        SV.now = SV.next;
        SV.next.data = NULL;
        if (!SV.now.data) { SV.busy = false; pthread_mutex_unlock(&SV.m); return NULL; }
        pthread_mutex_unlock(&SV.m);
        f = save_write(&SV.now, NULL, 0);
    }
}

void kb_rt_save_finish(void) {
    if (!SV.have_thread) return;
    pthread_join(SV.th, NULL);
    SV.have_thread = false;
    if (SV.failed) { SV.lost = true; kb_log(KB_LOG_WARN, "a save could not be put on the card"); }
}

bool kb_runtime_save_lost(void) { return SV.lost; }
void kb_rt_save_begin(void) { SV.lost = false; }

bool kb_rt_save(const char *save_dir, const char *id, const void *data, size_t len, char *err, size_t errlen) {
    save_job j;
    if (!save_path(save_dir, id, j.path, sizeof j.path)) { SETERR("no save folder"); return false; }
    j.data = malloc(len + 1);
    if (!j.data) { SETERR("out of memory"); return false; }
    memcpy(j.data, data, len);
    j.data[len] = 0;
    j.len = len;
    pthread_mutex_lock(&SV.m);
    bool failed = SV.failed;   /* the last one did not get there: this one is waited for, so the answer is certain */
    bool other = SV.busy && SV.next.data && strcmp(SV.next.path, j.path) != 0;   /* another program's save is waiting */
    if (SV.busy && !failed && !other) {
        free(SV.next.data);
        SV.next = j;
        SV.lost = false;
        pthread_mutex_unlock(&SV.m);
        return true;
    }
    pthread_mutex_unlock(&SV.m);
    kb_rt_save_finish();   /* the usual case: the thread has nothing left to do and this does not wait */
    mkdir(save_dir, 0755);
    FILE *f = save_write(&j, err, errlen);
    SV.lost = !f;
    if (!f) { free(j.data); return false; }
    SV.now = j;
    SV.busy = true;
    SV.failed = false;
    SV.have_thread = !failed && pthread_create(&SV.th, NULL, save_main, f) == 0;
    if (SV.have_thread) return true;
    bool ok = save_settle(&SV.now, f);
    free(SV.now.data);
    SV.now.data = NULL;
    SV.busy = false;
    SV.failed = SV.lost = !ok;
    if (!ok) SETERR("write failed");
    return ok;
}

/* a save still on its way to the card, as kb_rt_load_save() gives it */
static char *save_waiting(const char *path, size_t *len) {
    char *b = NULL;
    pthread_mutex_lock(&SV.m);
    const save_job *j = !SV.busy ? NULL : SV.next.data && !strcmp(SV.next.path, path) ? &SV.next : !strcmp(SV.now.path, path) ? &SV.now : NULL;
    if (j && (b = malloc(j->len + 1))) { memcpy(b, j->data, j->len + 1); *len = j->len; }
    pthread_mutex_unlock(&SV.m);
    return b;
}

char *kb_rt_load_save(const char *save_dir, const char *id, size_t *len) {
    char p[1024];
    if (!save_path(save_dir, id, p, sizeof p)) return NULL;
    char *w = save_waiting(p, len);
    if (w) return w;
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    char *b = malloc(KB_SAVE_MAX_BYTES + 1);
    size_t n = b ? fread(b, 1, KB_SAVE_MAX_BYTES + 1, f) : 0;
    fclose(f);
    if (!b || n > KB_SAVE_MAX_BYTES) { free(b); return NULL; }
    b[n] = 0;
    *len = n;
    return b;
}

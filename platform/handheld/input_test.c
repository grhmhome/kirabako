/* kirabako --input-test [SECONDS]: what the console sees from every input device.
 *
 * Lists each /dev/input/event* device with its name, USB ids, what Kirabako takes it for and the button and axis
 * codes it reports, then prints every button press and axis movement with the Kirabako button it becomes, for
 * SECONDS (default 30). Works while Kirabako is running. The codes it prints are what pad.cfg uses
 * ("289=A"). */
#ifdef __linux__
#define _DEFAULT_SOURCE
#include "input_test.h"
#include "kirabako/kb_handheld.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define NL(x) (((x) + sizeof(unsigned long) * 8 - 1) / (sizeof(unsigned long) * 8))
#define HAS(bit, arr) (((arr)[(bit) / (sizeof(unsigned long) * 8)] >> ((bit) % (sizeof(unsigned long) * 8))) & 1ul)
#define MAXD 32

static const char *const BTN_NAMES[KB_BTN_COUNT] = { "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "C", "L", "R", "START", "SELECT" };

static void print_buttons(kb_buttons b) {
    if (!b) { printf("(nothing)"); return; }
    for (int i = 0; i < KB_BTN_COUNT; i++) if (b & KB_BTN_MASK(i)) printf("%s ", BTN_NAMES[i]);
}

int kb_input_test(const char *dir, int seconds) {
    struct { int fd; char path[300]; char name[128]; kb_padmap map; kb_pad_state st; kb_buttons last; } *d = calloc(MAXD, sizeof *d);
    if (!d) return 1;
    int n = 0;
    DIR *dp = opendir(dir);
    if (!dp) { printf("cannot open %s: %s\n", dir, strerror(errno)); free(d); return 1; }
    printf("Input devices in %s:\n", dir);
    struct dirent *e;
    while ((e = readdir(dp)) && n < MAXD) {
        if (strncmp(e->d_name, "event", 5)) continue;
        snprintf(d[n].path, sizeof d[n].path, "%.200s/%.60s", dir, e->d_name);
        int fd = open(d[n].path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) { printf("\n%s: cannot open (%s; is this user in the 'input' group?)\n", d[n].path, strerror(errno)); continue; }
        unsigned long keys[NL(KEY_CNT)], abs[NL(ABS_CNT)];
        memset(keys, 0, sizeof keys);
        memset(abs, 0, sizeof abs);
        ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys);
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
        if (ioctl(fd, EVIOCGNAME(sizeof d[n].name - 1), d[n].name) < 0) snprintf(d[n].name, sizeof d[n].name, "?");
        struct input_id id;
        memset(&id, 0, sizeof id);
        ioctl(fd, EVIOCGID, &id);
        int kind = kb_input_kind(keys, NL(KEY_CNT), abs, NL(ABS_CNT));
        static const char *const KIND[] = { "ignored", "keyboard", "gamepad", "joystick" };
        printf("\n%s  \"%s\"  usb %04x:%04x  → %s", d[n].path, d[n].name, id.vendor, id.product, KIND[kind + 1]);
        if (kind != KB_INPUT_IGNORE) {
            kb_padmap_for_device(d[n].name, kind, &d[n].map);
            printf(" (%s map)", d[n].map.name);
        }
        printf("\n  buttons:");
        int shown = 0;
        for (int c = 256; c < KEY_CNT && shown < 40; c++) if (HAS(c, keys)) { printf(" %d", c); shown++; }   /* BTN_* only */
        if (!shown) printf(" none");
        printf("\n  axes:");
        shown = 0;
        for (int c = 0; c < ABS_CNT; c++)
            if (HAS(c, abs)) {
                struct input_absinfo ai;
                if (ioctl(fd, EVIOCGABS(c), &ai) == 0) printf(" %d(%d..%d)", c, ai.minimum, ai.maximum);
                else printf(" %d", c);
                if (c == d[n].map.stick_x) d[n].st.abs_min[0] = ai.minimum, d[n].st.abs_max[0] = ai.maximum;
                if (c == d[n].map.stick_y) d[n].st.abs_min[1] = ai.minimum, d[n].st.abs_max[1] = ai.maximum;
                shown++;
            }
        if (!shown) printf(" none");
        printf("\n");
        /* watch keyboards, pads, and any ignored device that has buttons or axes (to find out what an odd pad sends) */
        bool any = shown > 0;
        for (int c = 256; c < KEY_CNT && !any; c++) any = HAS(c, keys);
        if (kind == KB_INPUT_IGNORE && !any) { close(fd); continue; }
        d[n].fd = fd;
        n++;
    }
    closedir(dp);
    if (!n) { printf("\nNo game controllers or keyboards found.\n"); free(d); return 0; }
    printf("\nPress buttons and move the D-pad for %d seconds (codes are what pad.cfg uses, e.g. 289=A):\n", seconds);
    fflush(stdout);
    time_t end = time(NULL) + seconds;
    struct pollfd pf[MAXD];
    for (int i = 0; i < n; i++) { pf[i].fd = d[i].fd; pf[i].events = POLLIN; }
    while (time(NULL) < end) {
        if (poll(pf, (nfds_t)n, 250) <= 0) continue;
        for (int i = 0; i < n; i++) {
            if (!(pf[i].revents & POLLIN)) continue;
            struct input_event ev;
            while (read(d[i].fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
                if (ev.type == EV_KEY && ev.value != 2) printf("%s  button %d %s", d[i].path + strlen(dir) + 1, ev.code, ev.value ? "down" : "up  ");
                else if (ev.type == EV_ABS) printf("%s  axis %d = %d", d[i].path + strlen(dir) + 1, ev.code, ev.value);
                else continue;
                kb_pad_event(&d[i].st, &d[i].map, ev.type, ev.code, ev.value);
                kb_buttons b = kb_pad_buttons(&d[i].st);
                printf("   Kirabako: ");
                print_buttons(b);
                printf("\n");
                fflush(stdout);
                d[i].last = b;
            }
        }
    }
    for (int i = 0; i < n; i++) close(d[i].fd);
    free(d);
    printf("done.\n");
    return 0;
}
#else
typedef int kb_input_test_unused;   /* this file is for Linux only */
#endif

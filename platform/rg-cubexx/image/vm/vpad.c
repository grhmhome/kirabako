/* Test helper inside the virtual machine: the RG CubeXX's built-in pad and power button, made with uinput.
 * Reads lines from the FIFO /run/vpad:  key CODE down|up   tap CODE MS   hat AXIS VALUE   wait MS */
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
static int make(const char *name, const int *keys, int n, int abs) {
    int fd = open("/dev/uinput", O_WRONLY);
    struct uinput_setup s;
    memset(&s, 0, sizeof s);
    s.id.bustype = BUS_HOST; s.id.vendor = 1; s.id.product = 1;
    snprintf(s.name, sizeof s.name, "%s", name);
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    for (int i = 0; i < n; i++) ioctl(fd, UI_SET_KEYBIT, keys[i]);
    if (abs) {
        ioctl(fd, UI_SET_EVBIT, EV_ABS);
        const int ax[6] = { ABS_HAT0X, ABS_HAT0Y, 2, 3, 4, 5 };
        for (int i = 0; i < 6; i++) {
            struct uinput_abs_setup a;
            memset(&a, 0, sizeof a);
            a.code = (__u16)ax[i];
            a.absinfo.minimum = i < 2 ? -1 : -4096; a.absinfo.maximum = i < 2 ? 1 : 4096;
            ioctl(fd, UI_SET_ABSBIT, ax[i]);
            ioctl(fd, UI_ABS_SETUP, &a);
        }
    }
    ioctl(fd, UI_DEV_SETUP, &s);
    ioctl(fd, UI_DEV_CREATE);
    return fd;
}
static void ev(int fd, int t, int c, int v) {
    struct input_event e[2];
    memset(e, 0, sizeof e);
    e[0].type = (__u16)t; e[0].code = (__u16)c; e[0].value = v; e[1].type = EV_SYN;
    if (write(fd, e, sizeof e) < 0) perror("vpad");
}
int main(void) {
    static const int pad[] = { 304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, KEY_VOLUMEUP, KEY_VOLUMEDOWN };
    static const int pwr[] = { KEY_POWER };
    int p = make("Anbernic RG CubeXX Controller", pad, 15, 1), w = make("axp2101-pek", pwr, 1, 0);
    mkfifo("/run/vpad", 0600);
    for (;;) {
        FILE *f = fopen("/run/vpad", "r");
        char l[128], c[16], a[16];
        int x, y;
        while (f && fgets(l, sizeof l, f)) {
            if (sscanf(l, "tap %d %d", &x, &y) == 2) { int fd = x == KEY_POWER ? w : p; ev(fd, EV_KEY, x, 1); usleep((unsigned)(y < 250 ? 250 : y) * 1000); ev(fd, EV_KEY, x, 0); usleep(250000); }
            else if (sscanf(l, "key %d %15s", &x, a) == 2) ev(x == KEY_POWER ? w : p, EV_KEY, x, a[0] == 'd');
            else if (sscanf(l, "hat %d %d", &x, &y) == 2) { ev(p, EV_ABS, x, y); usleep(250000); ev(p, EV_ABS, x, 0); usleep(250000); }
            else if (sscanf(l, "%15s %d", c, &x) == 2 && !strcmp(c, "wait")) usleep((unsigned)x * 1000);
        }
        if (f) fclose(f);
    }
}

/* Handheld support: framebuffer conversion (formats, scales, orientations, borders), gamepad mapping
 * (Anbernic H700 codes, generic pads, keyboard, overrides), device services against a fake sysfs and
 * fake commands, the OS Device page, and (on Linux) the whole OS running through the framebuffer
 * backend with an in-memory framebuffer. */
#define _DEFAULT_SOURCE
#include "kb_test.h"
#include "os.h"

#include <sys/stat.h>
#include <unistd.h>
#include <stdbool.h>
#include "kbt_win.h"

#define B(x) KB_BTN_MASK(KB_BTN_##x)

/* ------------------------------------------------------------------ framebuffer */
static uint32_t src[KB_SCREEN_W * KB_SCREEN_H];

static void make_src(void) {
    static const uint32_t pal[5] = { 0xFF101820, 0xFF305080, 0xFF60A0C0, 0xFFC0E0F0, 0xFFF8F8F8 };
    for (int y = 0; y < KB_SCREEN_H; y++)
        for (int x = 0; x < KB_SCREEN_W; x++) src[y * KB_SCREEN_W + x] = pal[(x / 7 + y / 5 + (x * y) % 3) % 5];
    src[0] = 0xFFFF0000;   /* corners are unique so orientation is checkable */
    src[KB_SCREEN_W - 1] = 0xFF00FF00;
    src[(KB_SCREEN_H - 1) * KB_SCREEN_W] = 0xFF0000FF;
}

static uint32_t get(const uint8_t *fb, int stride, int bytes, int x, int y) {
    const uint8_t *p = fb + (size_t)y * (size_t)stride + (size_t)x * (size_t)bytes;
    uint32_t v = 0;
    for (int i = 0; i < bytes; i++) v |= (uint32_t)p[i] << (8 * i);
    return v;
}

static void check_present(int w, int h, kb_scale_mode mode, const kb_fb_format *f, const char *what) {
    kbt_current = what;
    kb_layout L;
    CHECK(kb_layout_compute(w, h, mode, 0, 0, &L));
    int bytes = f->bpp / 8, stride = w * bytes + 12;   /* padded lines, like real drivers */
    uint8_t *fb = (uint8_t *)malloc((size_t)stride * (size_t)h);
    memset(fb, 0xA5, (size_t)stride * (size_t)h);
    kb_fb_present(src, &L, KB_ORIENT_0, f, fb, stride);
    uint32_t sentinel = get((const uint8_t *)"\xA5\xA5\xA5\xA5", 0, bytes, 0, 0);
    int bad = 0, border_touched = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t v = get(fb, stride, bytes, x, y);
            bool in = x >= L.x && x < L.x + L.size && y >= L.y && y < L.y + L.size;
            if (!in) { border_touched += v != sentinel; continue; }
            int cx = (x - L.x) * KB_SCREEN_W / L.size, cy = (y - L.y) * KB_SCREEN_H / L.size;
            if (v != kb_fb_pack(f, src[cy * KB_SCREEN_W + cx])) bad++;
        }
    CHECK_EQ(bad, 0);
    CHECK_EQ(border_touched, 0);
    if (mode == KB_SCALE_INTEGER && w == 720 && h == 720) { CHECK_EQ(L.size, 720); CHECK_EQ(L.integer_scale, 3); CHECK_EQ(L.x, 0); }
    /* clearing paints black everywhere */
    kb_fb_clear(f, fb, stride, w, h);
    CHECK_EQ(get(fb, stride, bytes, w - 1, h - 1), kb_fb_pack(f, 0xFF000000));
    free(fb);
}

static void test_fb_formats_and_sizes(void) {
    make_src();
    kb_fb_format xrgb = { 32, 16, 8, 8, 8, 0, 8, 0 }, bgrx = { 32, 0, 8, 8, 8, 16, 8, 0 }, rgb565 = { 16, 11, 5, 5, 6, 0, 5, 0 },
                 rgb24 = { 24, 16, 8, 8, 8, 0, 8, 0 };
    check_present(720, 720, KB_SCALE_INTEGER, &xrgb, "cubexx 720x720 xrgb");
    check_present(720, 720, KB_SCALE_INTEGER, &bgrx, "720x720 bgrx");
    check_present(640, 480, KB_SCALE_INTEGER, &rgb565, "640x480 rgb565");
    check_present(640, 480, KB_SCALE_FIT, &xrgb, "640x480 fill");
    check_present(720, 480, KB_SCALE_INTEGER, &rgb24, "720x480 24bpp");
    check_present(1280, 720, KB_SCALE_FIT, &xrgb, "1280x720 fill");
    check_present(240, 240, KB_SCALE_INTEGER, &rgb565, "240x240");
    kbt_current = "pack";
    CHECK_EQ(kb_fb_pack(&xrgb, 0xFF123456), 0x123456u);
    CHECK_EQ(kb_fb_pack(&bgrx, 0xFF123456), 0x563412u);
    CHECK_EQ(kb_fb_pack(&rgb565, 0xFFFFFFFF), 0xFFFFu);
    CHECK_EQ(kb_fb_pack(&rgb565, 0xFFF80000), 0xF800u);
}

static void test_fb_orientation(void) {
    make_src();
    kb_fb_format f = { 32, 16, 8, 8, 8, 0, 8, 0 };
    kb_layout L;
    kb_layout_compute(720, 720, KB_SCALE_INTEGER, 0, 0, &L);
    static uint8_t fb[720 * 720 * 4];
    struct { kb_orientation o; int x, y; } red_at[4] = { { KB_ORIENT_0, 0, 0 }, { KB_ORIENT_90, 719, 0 }, { KB_ORIENT_180, 719, 719 }, { KB_ORIENT_270, 0, 719 } };
    for (int k = 0; k < 4; k++) {
        kb_fb_present(src, &L, red_at[k].o, &f, fb, 720 * 4);
        CHECK_EQ(get(fb, 720 * 4, 4, red_at[k].x, red_at[k].y), 0xFF0000u);   /* console (0,0) is red */
    }
    /* 90° clockwise: the console's top-right (green) goes to the bottom-right */
    kb_fb_present(src, &L, KB_ORIENT_90, &f, fb, 720 * 4);
    CHECK_EQ(get(fb, 720 * 4, 4, 719, 719), 0x00FF00u);
    CHECK_EQ(get(fb, 720 * 4, 4, 0, 0), 0x0000FFu);
}

/* ------------------------------------------------------------------ pads */
enum { EK = 1, EA = 3 };

static void test_padmaps(void) {
    kb_padmap m;
    kb_pad_state s;
    kb_padmap_for_device("Deeplay-keys", true, &m);
    CHECK(strcmp(m.name, "anbernic-h700") == 0);
    kb_padmap_for_device("ANBERNIC-keys", true, &m);
    CHECK(strcmp(m.name, "anbernic-h700") == 0);
    kb_padmap_for_device("Anbernic RG CubeXX Controller", true, &m);
    CHECK(strcmp(m.name, "anbernic-h700") == 0);
    kb_padmap_for_device("RG35XX Gamepad", true, &m);
    CHECK(strcmp(m.name, "anbernic-h700") == 0);
    memset(&s, 0, sizeof s);
    struct { int code; kb_buttons want; } A[] = {
        { 306, B(A) }, { 305, B(B) }, { 307, B(B) }, { 304, B(C) }, { 308, B(L) }, { 309, B(R) },
        { 314, B(L) }, { 315, B(R) }, { 310, B(SELECT) }, { 311, B(START) }, { 312, 0 },
    };
    for (size_t i = 0; i < sizeof A / sizeof A[0]; i++) {
        kb_pad_event(&s, &m, EK, A[i].code, 1);
        CHECK_EQ(kb_pad_buttons(&s), A[i].want);
        kb_pad_event(&s, &m, EK, A[i].code, 0);
        CHECK_EQ(kb_pad_buttons(&s), 0);
    }
    /* hat D-pad */
    kb_pad_event(&s, &m, EA, 16, -1); CHECK_EQ(kb_pad_buttons(&s), B(LEFT));
    kb_pad_event(&s, &m, EA, 17, 1);  CHECK_EQ(kb_pad_buttons(&s), B(LEFT) | B(DOWN));
    kb_pad_event(&s, &m, EA, 16, 0); kb_pad_event(&s, &m, EA, 17, 0);
    CHECK_EQ(kb_pad_buttons(&s), 0);
    /* the left stick (ABS 2/3 on this pad) works as a D-pad with a dead zone, any range */
    s.abs_min[0] = s.abs_min[1] = 0; s.abs_max[0] = s.abs_max[1] = 4096;
    kb_pad_event(&s, &m, EA, 2, 2100); CHECK_EQ(kb_pad_buttons(&s), 0);          /* near centre */
    kb_pad_event(&s, &m, EA, 2, 4000); CHECK_EQ(kb_pad_buttons(&s), B(RIGHT));
    kb_pad_event(&s, &m, EA, 3, 100);  CHECK_EQ(kb_pad_buttons(&s), B(RIGHT) | B(UP));
    kb_pad_event(&s, &m, EA, 2, 2048); kb_pad_event(&s, &m, EA, 3, 2048);
    CHECK_EQ(kb_pad_buttons(&s), 0);
    /* the hat wins over the stick on the same axis */
    kb_pad_event(&s, &m, EA, 2, 4000); kb_pad_event(&s, &m, EA, 16, -1);
    CHECK_EQ(kb_pad_buttons(&s), B(LEFT));
    /* autorepeat (value 2) keeps the button down */
    memset(&s, 0, sizeof s);
    kb_pad_event(&s, &m, EK, 306, 1); kb_pad_event(&s, &m, EK, 306, 2);
    CHECK_EQ(kb_pad_buttons(&s), B(A));

    kb_padmap_for_device("Xbox Wireless Controller", true, &m);
    CHECK(strcmp(m.name, "generic-gamepad") == 0);
    memset(&s, 0, sizeof s);
    kb_pad_event(&s, &m, EK, 315, 1); CHECK_EQ(kb_pad_buttons(&s), B(START));
    kb_pad_event(&s, &m, EK, 315, 0);
    kb_pad_event(&s, &m, EK, 544, 1); CHECK_EQ(kb_pad_buttons(&s), B(UP));
    kb_pad_event(&s, &m, EK, 544, 0);
    kb_pad_event(&s, &m, EA, 0, -30000); CHECK_EQ(kb_pad_buttons(&s), B(LEFT));   /* unknown range: ±32767 */

    kb_padmap_for_device("AT Translated Set 2 keyboard", false, &m);
    CHECK(strcmp(m.name, "keyboard") == 0);
    memset(&s, 0, sizeof s);
    kb_pad_event(&s, &m, EK, 44, 1); CHECK_EQ(kb_pad_buttons(&s), B(A));   /* Z */
    kb_pad_event(&s, &m, EK, 44, 0);
    kb_pad_event(&s, &m, EK, 1, 1); CHECK_EQ(kb_pad_buttons(&s), B(START) | B(SELECT));   /* Esc = home */
}

static void test_joysticks_and_kinds(void) {
    enum { EK_ = 1, EA_ = 3 };
    kb_padmap m;
    kb_pad_state s;
    /* SNES-style USB pad: joystick buttons 288..297, D-pad on ABS_X/ABS_Y 0..255 */
    unsigned long keys[16], abs[2];
    memset(keys, 0, sizeof keys); memset(abs, 0, sizeof abs);
    size_t per = sizeof(unsigned long) * 8;
#define SETK(c) (keys[(c) / per] |= 1ul << ((c) % per))
#define SETA(c) (abs[(c) / per] |= 1ul << ((c) % per))
    for (int c = 288; c <= 297; c++) SETK(c);
    CHECK_EQ(kb_input_kind(keys, 16, abs, 2), KB_INPUT_IGNORE);        /* buttons but nothing to steer with */
    SETA(0); SETA(1);
    CHECK_EQ(kb_input_kind(keys, 16, abs, 2), KB_INPUT_JOYSTICK);
    memset(abs, 0, sizeof abs); SETA(16); SETA(17);
    CHECK_EQ(kb_input_kind(keys, 16, abs, 2), KB_INPUT_JOYSTICK);      /* a hat works too */
    SETK(304);
    CHECK_EQ(kb_input_kind(keys, 16, abs, 2), KB_INPUT_GAMEPAD);       /* standard codes win */
    memset(keys, 0, sizeof keys); SETK(44); SETK(28);
    CHECK_EQ(kb_input_kind(keys, 16, NULL, 0), KB_INPUT_KEYBOARD);
    memset(keys, 0, sizeof keys); SETK(116);                           /* KEY_POWER alone */
    CHECK_EQ(kb_input_kind(keys, 16, NULL, 0), KB_INPUT_IGNORE);
    CHECK_EQ(kb_input_kind(keys, 2, NULL, 0), KB_INPUT_IGNORE);        /* short arrays are safe */
#undef SETK
#undef SETA
    kb_padmap_for_device("USB Gamepad", KB_INPUT_JOYSTICK, &m);
    CHECK(strcmp(m.name, "usb-joystick") == 0);
    memset(&s, 0, sizeof s);
    s.abs_min[0] = s.abs_min[1] = 0; s.abs_max[0] = s.abs_max[1] = 255;
    kb_pad_event(&s, &m, EK_, 289, 1); CHECK_EQ(kb_pad_buttons(&s), B(A)); kb_pad_event(&s, &m, EK_, 289, 0);
    kb_pad_event(&s, &m, EK_, 290, 1); CHECK_EQ(kb_pad_buttons(&s), B(B)); kb_pad_event(&s, &m, EK_, 290, 0);
    kb_pad_event(&s, &m, EK_, 288, 1); CHECK_EQ(kb_pad_buttons(&s), B(C)); kb_pad_event(&s, &m, EK_, 288, 0);
    kb_pad_event(&s, &m, EK_, 291, 1); CHECK_EQ(kb_pad_buttons(&s), B(C)); kb_pad_event(&s, &m, EK_, 291, 0);
    kb_pad_event(&s, &m, EK_, 292, 1); CHECK_EQ(kb_pad_buttons(&s), B(L)); kb_pad_event(&s, &m, EK_, 292, 0);
    kb_pad_event(&s, &m, EK_, 293, 1); CHECK_EQ(kb_pad_buttons(&s), B(R)); kb_pad_event(&s, &m, EK_, 293, 0);
    kb_pad_event(&s, &m, EK_, 296, 1); CHECK_EQ(kb_pad_buttons(&s), B(SELECT)); kb_pad_event(&s, &m, EK_, 296, 0);
    kb_pad_event(&s, &m, EK_, 297, 1); CHECK_EQ(kb_pad_buttons(&s), B(START)); kb_pad_event(&s, &m, EK_, 297, 0);
    kb_pad_event(&s, &m, EA_, 0, 127); kb_pad_event(&s, &m, EA_, 1, 128); CHECK_EQ(kb_pad_buttons(&s), 0);   /* centred */
    kb_pad_event(&s, &m, EA_, 0, 0);   CHECK_EQ(kb_pad_buttons(&s), B(LEFT));
    kb_pad_event(&s, &m, EA_, 0, 255); CHECK_EQ(kb_pad_buttons(&s), B(RIGHT));
    kb_pad_event(&s, &m, EA_, 0, 127); kb_pad_event(&s, &m, EA_, 1, 0); CHECK_EQ(kb_pad_buttons(&s), B(UP));
    kb_pad_event(&s, &m, EA_, 1, 255); CHECK_EQ(kb_pad_buttons(&s), B(DOWN));
}

/* skipping unchanged lines writes exactly what a full copy writes */
static void test_fb_present_diff(void) {
    make_src();
    static uint32_t frame[KB_SCREEN_W * KB_SCREEN_H], prev[KB_SCREEN_W * KB_SCREEN_H];
    memcpy(frame, src, sizeof frame);
    kb_fb_format f16 = { 16, 11, 5, 5, 6, 0, 5, 0 };
    for (int o = 0; o < 4; o++) {
        kb_layout L;
        kb_layout_compute(1280, 720, KB_SCALE_INTEGER, 0, 0, &L);
        static uint8_t a[1280 * 720 * 2], b[1280 * 720 * 2];
        memset(a, 0x55, sizeof a); memset(b, 0x55, sizeof b);
        kb_fb_prev_reset(prev);
        CHECK_EQ(kb_fb_present_diff(frame, prev, &L, (kb_orientation)o, &f16, b, 1280 * 2), 720);   /* first: all rows */
        CHECK_EQ(kb_fb_present_diff(frame, prev, &L, (kb_orientation)o, &f16, b, 1280 * 2), 0);     /* same frame: none */
        frame[17 * KB_SCREEN_W + 3] ^= 0x00FFFFFFu;                                               /* one pixel */
        int rows = kb_fb_present_diff(frame, prev, &L, (kb_orientation)o, &f16, b, 1280 * 2);
        CHECK(rows == 3);                                                                         /* one console line = 3 rows */
        kb_fb_present(frame, &L, (kb_orientation)o, &f16, a, 1280 * 2);
        CHECK(memcmp(a, b, sizeof a) == 0);
    }
}

static void test_padmap_overrides(void) {
    kb_padmap m;
    kb_pad_state s;
    char err[128];
    kb_padmap_anbernic_h700(&m);
    const char *t = "# swap A/B for a Japanese layout\n304 = b\n305=A\n307=none\nstick=0,1\n";
    CHECK_EQ(kb_padmap_parse(&m, t, strlen(t), err, sizeof err), 4);
    memset(&s, 0, sizeof s);
    kb_pad_event(&s, &m, EK, 304, 1); CHECK_EQ(kb_pad_buttons(&s), B(B));
    kb_pad_event(&s, &m, EK, 304, 0);
    kb_pad_event(&s, &m, EK, 307, 1); CHECK_EQ(kb_pad_buttons(&s), 0);
    CHECK_EQ(m.stick_x, 0); CHECK_EQ(m.stick_y, 1);
    const char *bad[] = { "304\n", "abc=A\n", "304=JUMP\n", "stick=1\n", "99999=A\n" };
    for (int i = 0; i < 5; i++) {
        err[0] = '\0';
        CHECK_EQ(kb_padmap_parse(&m, bad[i], strlen(bad[i]), err, sizeof err), -1);
        CHECK(err[0] != '\0');
    }
    /* the table never overflows */
    for (int i = 0; i < 40; i++) { char l[32]; snprintf(l, sizeof l, "%d=A\n", 400 + i); kb_padmap_parse(&m, l, strlen(l), err, sizeof err); }
    CHECK(m.ncodes <= KB_PAD_MAX_CODES);
}

/* the Kirabako handheld's own buttons (platform/raspberry-pi/handheld/kirabako-handheld.dts), and HOME + D-pad */
static void test_kirabako_buttons(void) {
    unsigned long keys[16] = { 0 }, abs[2] = { 0 };
    const int codes[12] = { 304, 305, 306, 310, 311, 314, 315, 316, 544, 545, 546, 547 };
    const kb_buttons want[12] = { B(A), B(B), B(C), B(L), B(R), B(SELECT), B(START), 0, B(UP), B(DOWN), B(LEFT), B(RIGHT) };
    for (int i = 0; i < 12; i++) keys[(size_t)codes[i] / (8 * sizeof(long))] |= 1ul << ((size_t)codes[i] % (8 * sizeof(long)));
    CHECK_EQ(kb_input_kind(keys, 16, abs, 2), KB_INPUT_GAMEPAD);
    kb_padmap m;
    kb_padmap_for_device("Kirabako buttons", KB_INPUT_GAMEPAD, &m);
    CHECK(strcmp(m.name, "kirabako") == 0);
    for (int i = 0; i < 12; i++) {
        kb_pad_state s;
        memset(&s, 0, sizeof s);
        kb_pad_event(&s, &m, EK, codes[i], 1);
        CHECK_EQ(kb_pad_buttons(&s), want[i]);
    }
    CHECK_EQ(kb_padmap_menu_code(&m), 316);
    char err[128];
    CHECK_EQ(kb_padmap_parse(&m, "316=START\n", 10, err, sizeof err), 1);   /* a pad.cfg may take HOME away */
    CHECK_EQ(kb_padmap_menu_code(&m), 0);
    kb_padmap_anbernic_h700(&m);
    CHECK_EQ(kb_padmap_menu_code(&m), 312);
    kb_padmap_generic(&m);
    CHECK_EQ(kb_padmap_menu_code(&m), 0);

    kb_buttons eaten = 0;
    uint32_t sys = 0;
    CHECK_EQ(kb_home_dpad(B(UP) | B(A), &sys, &eaten), B(UP) | B(A)); CHECK_EQ(sys, 0);
    sys = KB_SYS_MENU;
    CHECK_EQ(kb_home_dpad(B(UP) | B(A), &sys, &eaten), B(A)); CHECK_EQ(sys, KB_SYS_MENU | KB_SYS_SOUND_UP);
    sys = 0;   /* HOME let go first: the game still does not see the direction */
    CHECK_EQ(kb_home_dpad(B(UP), &sys, &eaten), 0); CHECK_EQ(sys, 0);
    CHECK_EQ(kb_home_dpad(0, &sys, &eaten), 0);
    CHECK_EQ(kb_home_dpad(B(UP), &sys, &eaten), B(UP));
    sys = KB_SYS_MENU; kb_home_dpad(B(DOWN), &sys, &eaten); CHECK_EQ(sys, KB_SYS_MENU | KB_SYS_SOUND_DOWN);
    sys = KB_SYS_MENU; kb_home_dpad(B(LEFT), &sys, &eaten); CHECK_EQ(sys, KB_SYS_MENU | KB_SYS_LIGHT_DOWN);
    sys = KB_SYS_MENU; kb_home_dpad(B(RIGHT), &sys, &eaten); CHECK_EQ(sys, KB_SYS_MENU | KB_SYS_LIGHT_UP);
}

/* ------------------------------------------------------------------ device services */
static char ROOT[256];

static void put_file(const char *rel, const char *text) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", ROOT, rel);
    char d[512];
    snprintf(d, sizeof d, "%s", p);
    char *slash = strrchr(d, '/');
    if (slash) { *slash = '\0'; kb_platform_mkdirs(d); }
    FILE *f = fopen(p, "w");
    if (f) { fputs(text, f); fclose(f); }
}

static char *slurp(const char *rel) {
    char p[512];
    snprintf(p, sizeof p, "%s/%s", ROOT, rel);
    FILE *f = fopen(p, "r");
    if (!f) return NULL;
    static char b[256];
    size_t n = fread(b, 1, sizeof b - 1, f);
    b[n] = '\0';
    fclose(f);
    return b;
}

static void fake_device(void) {
    snprintf(ROOT, sizeof ROOT, "%s/test_handheld_data", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (system(cmd) != 0) {}
    kb_platform_mkdirs(ROOT);
    put_file("sys/class/power_supply/axp2202-battery/type", "Battery\n");
    put_file("sys/class/power_supply/axp2202-battery/capacity", "76\n");
    put_file("sys/class/power_supply/axp2202-battery/status", "Charging\n");
    put_file("sys/class/power_supply/axp2202-usb/type", "USB\n");
    put_file("sys/class/backlight/backlight/brightness", "128\n");
    put_file("sys/class/backlight/backlight/max_brightness", "255\n");
    put_file("sys/class/net/wlan0/operstate", "down\n");
    put_file("sys/class/net/wlan0/wireless/.keep", "");
    char v[600];
    snprintf(v, sizeof v, "%s/sys", ROOT); setenv("KIRABAKO_SYSFS", v, 1);
    setenv("KIRABAKO_DEVICE_MODEL", "Anbernic RG CubeXX", 1);
    snprintf(v, sizeof v, "echo sleep >> '%s/log'", ROOT); setenv("KIRABAKO_CMD_SLEEP", v, 1);
    snprintf(v, sizeof v, "echo off >> '%s/log'", ROOT); setenv("KIRABAKO_CMD_POWEROFF", v, 1);
    snprintf(v, sizeof v, "echo reboot >> '%s/log'", ROOT); setenv("KIRABAKO_CMD_REBOOT", v, 1);
    unsetenv("KIRABAKO_CMD_BRIGHTNESS");
    unsetenv("KIRABAKO_CMD_BRIGHTNESS_GET");
    setenv("KIRABAKO_FRONTEND_NAME", "KNULLI", 1);
    snprintf(v, sizeof v, "%s/frontend.flag", ROOT); setenv("KIRABAKO_FRONTEND_FLAG", v, 1);
    kb_device_reset();
}

static void no_device(void) {
    const char *vars[] = { "KIRABAKO_SYSFS", "KIRABAKO_DEVICE_MODEL", "KIRABAKO_CMD_SLEEP", "KIRABAKO_CMD_POWEROFF",
                           "KIRABAKO_CMD_REBOOT", "KIRABAKO_CMD_BRIGHTNESS", "KIRABAKO_CMD_BRIGHTNESS_GET", "KIRABAKO_FRONTEND_NAME",
                           "KIRABAKO_FRONTEND_FLAG" };
    for (size_t i = 0; i < sizeof vars / sizeof vars[0]; i++) unsetenv(vars[i]);
    kb_device_reset();
}

static void test_device_services(void) {
    no_device();
    kb_device_game_speed(true);   /* nothing happens on a computer */
    kb_device_info d;
    kb_device_query(&d);
    CHECK(!d.present && !kb_device_present());
    CHECK(!kb_device_sleep() && !kb_device_poweroff() && !kb_device_set_brightness(50));

    fake_device();
    kb_device_query(&d);
    CHECK(d.present);
    CHECK(strcmp(d.model, "Anbernic RG CubeXX") == 0);
    CHECK(d.has_battery); CHECK_EQ(d.battery_pct, 76); CHECK(d.charging); CHECK(!d.battery_full);
    CHECK(d.has_brightness); CHECK_EQ(d.brightness_pct, 50);
    CHECK(d.can_sleep && d.can_poweroff && d.can_reboot && d.can_switch_frontend);
    CHECK(strcmp(d.frontend_name, "KNULLI") == 0);
    CHECK(d.wifi_present); CHECK(!d.wifi_up);
    /* brightness through sysfs (no command configured): 80% of 255 */
    CHECK(kb_device_set_brightness(80));
    CHECK(strcmp(slurp("sys/class/backlight/backlight/brightness"), "204\n") == 0);
    kb_device_query(&d);
    CHECK_EQ(d.brightness_pct, 80);
    CHECK(kb_device_set_brightness(0));   /* clamped to 1 */
    CHECK(strcmp(slurp("sys/class/backlight/backlight/brightness"), "3\n") == 0);
#ifndef _WIN32   /* (a console's shell commands: there is no console that runs Windows) */
    /* full speed for games, the kernel's choice in the menus; only where the launcher asks for it */
    put_file("sys/devices/system/cpu/cpufreq/policy0/scaling_governor", "schedutil");
    kb_device_game_speed(true);
    CHECK(strcmp(slurp("sys/devices/system/cpu/cpufreq/policy0/scaling_governor"), "schedutil") == 0);
    setenv("KIRABAKO_CPU_GAMES", "performance", 1);
    setenv("KIRABAKO_CPU_MENUS", "schedutil", 1);
    kb_device_reset();
    kb_device_game_speed(true);
    CHECK(strcmp(slurp("sys/devices/system/cpu/cpufreq/policy0/scaling_governor"), "performance") == 0);
    kb_device_game_speed(false);
    CHECK(strcmp(slurp("sys/devices/system/cpu/cpufreq/policy0/scaling_governor"), "schedutil") == 0);
    unsetenv("KIRABAKO_CPU_GAMES"); unsetenv("KIRABAKO_CPU_MENUS");
    /* through a command */
    char v[600];
    snprintf(v, sizeof v, "echo bright %%d >> '%s/log'", ROOT);
    setenv("KIRABAKO_CMD_BRIGHTNESS", v, 1);
    setenv("KIRABAKO_CMD_BRIGHTNESS_GET", "echo 37", 1);
    kb_device_reset();
    kb_device_query(&d);
    CHECK_EQ(d.brightness_pct, 37);
    CHECK(kb_device_set_brightness(42));
    CHECK(kb_device_sleep());
    CHECK(kb_device_reboot());
    CHECK(kb_device_poweroff());
    CHECK(strcmp(slurp("log"), "bright 42\nsleep\nreboot\noff\n") == 0);
#endif
    CHECK(kb_device_request_frontend());
    CHECK(slurp("frontend.flag") != NULL);
    /* discharging, full */
    put_file("sys/class/power_supply/axp2202-battery/status", "Full\n");
    put_file("sys/class/power_supply/axp2202-battery/capacity", "100\n");
    kb_device_query(&d);
    CHECK(d.battery_full && !d.charging && d.battery_pct == 100);
    no_device();
}

/* ------------------------------------------------------------------ OS Device page */
static kb_buttons S[3000];
static int SN;
static void tap(kb_buttons m) { S[SN++] = m; S[SN++] = m; S[SN++] = 0; S[SN++] = 0; }
static void taps(kb_buttons m, int n) { while (n-- > 0) tap(m); }
static void idle(int n) { while (n-- > 0) S[SN++] = 0; }
static os_scene g_scene_seen[64];
static int g_nscene;
static uint32_t g_last[KB_SCREEN_W * KB_SCREEN_H];
static void frame_hook(void *u, kb_hal *h, const uint32_t *argb, kb_present_opts *p) {
    (void)u; (void)h; (void)p;
    if (argb) memcpy(g_last, argb, sizeof g_last);
    os_scene sc = os_current_scene();
    if (g_nscene == 0 || g_scene_seen[g_nscene - 1] != sc) if (g_nscene < 64) g_scene_seen[g_nscene++] = sc;
}
static bool saw(os_scene s) { for (int i = 0; i < g_nscene; i++) if (g_scene_seen[i] == s) return true; return false; }

static void run_os_script(kb_hal *hal, const char *data) {
    os_config oc = { .data_dir = data };
    kb_hal_headless_script(hal, S, SN);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = (uint64_t)SN + 5;
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    cfg.hooks.frame = frame_hook;
    g_nscene = 0;
    kb_app app = os_app(&oc);
    CHECK_EQ(kb_run(&app, &cfg), 0);
    CHECK_EQ(kb_get_stats()->failed_frames, 0);
    CHECK_EQ(kb_violations()->total, 0);
    kb_hal_headless_script(hal, NULL, 0);
}

static void test_os_device_page(void) {
    fake_device();
    char data[400];
    snprintf(data, sizeof data, "%s/os", ROOT);
    kb_platform_mkdirs(data);
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_set_output(hal, 720, 720);
    /* main → Settings (third tile) → Device (5th row) → brightness up ×3 → Sleep → Power off (confirm) */
    SN = 0;
    taps(B(RIGHT), 2); tap(B(A));     /* SETTINGS tile */
    taps(B(DOWN), 4); tap(B(A));      /* Device */
    idle(10);
    taps(B(RIGHT), 3);                /* brightness 50 → 80 (sysfs) */
    tap(B(DOWN)); tap(B(A));          /* Sleep */
    idle(10);
    taps(B(DOWN), 2); tap(B(A));      /* Power off → confirm */
    tap(B(RIGHT)); tap(B(A));         /* YES */
    idle(10);
    run_os_script(hal, data);
    CHECK(saw(OS_SCENE_SETTINGS));
    CHECK(saw(OS_SCENE_DEVICE));
    char *b = slurp("sys/class/backlight/backlight/brightness");
    CHECK(b && strcmp(b, "204\n") == 0);
    b = slurp("log");
#ifndef _WIN32
    CHECK(b && strcmp(b, "sleep\noff\n") == 0);
#else
    (void)b;
#endif
    /* hand over to the base system's menu: the flag is written and the OS quits by itself */
    SN = 0;
    taps(B(RIGHT), 2); tap(B(A));
    taps(B(DOWN), 4); tap(B(A));
    taps(B(DOWN), 4); tap(B(A));      /* Open KNULLI */
    tap(B(RIGHT)); tap(B(A));
    idle(200);
    run_os_script(hal, data);
    CHECK(slurp("frontend.flag") != NULL);
    CHECK(kb_get_stats()->frame < (uint64_t)SN);   /* quit early */
    /* the main menu header shows the battery */
    SN = 0;
    idle(20);
    run_os_script(hal, data);
    CHECK_EQ(os_current_scene(), OS_SCENE_MAIN);
    no_device();
    /* without a device the Settings list is unchanged: row 5 is About */
    SN = 0;
    taps(B(RIGHT), 2); tap(B(A));
    taps(B(DOWN), 4); tap(B(A));
    idle(5);
    run_os_script(hal, data);
    CHECK(saw(OS_SCENE_ABOUT));
    CHECK(!saw(OS_SCENE_DEVICE));
    kb_hal_headless_set_output(hal, 240, 240);
}

/* ------------------------------------------------------------------ clock, status line, the console's own keys */
static void test_clock(void) {
    kb_clock c;
    char b[24];
    setenv("KIRABAKO_FAKE_TIME", "2026-12-23 22:35", 1);
    CHECK(kb_clock_get(&c));
    CHECK(c.year == 2026 && c.month == 12 && c.day == 23 && c.hour == 22 && c.minute == 35);
    kb_clock_text(&c, false, b, sizeof b); CHECK(strcmp(b, "10:35 PM") == 0);
    kb_clock_text(&c, true, b, sizeof b);  CHECK(strcmp(b, "22:35") == 0);
    c.hour = 0; c.minute = 5; kb_clock_text(&c, false, b, sizeof b); CHECK(strcmp(b, "12:05 AM") == 0);
    c.hour = 12; kb_clock_text(&c, false, b, sizeof b); CHECK(strcmp(b, "12:05 PM") == 0);
    kb_clock_text(NULL, false, b, sizeof b); CHECK(strcmp(b, "--:--") == 0);
    CHECK_EQ(kb_clock_days(2028, 2), 29); CHECK_EQ(kb_clock_days(2100, 2), 28); CHECK_EQ(kb_clock_days(2026, 12), 31);
    CHECK_EQ(kb_clock_weekday(2026, 12, 23), 3); CHECK_EQ(kb_clock_weekday(2028, 2, 29), 2);
    /* a clock that was never set */
    setenv("KIRABAKO_FAKE_TIME", "1970-01-01 00:03", 1); CHECK(!kb_clock_get(&c));
    setenv("KIRABAKO_FAKE_TIME", "unknown", 1); CHECK(!kb_clock_get(&c));
    unsetenv("KIRABAKO_FAKE_TIME");
    CHECK(kb_clock_get(&c));   /* this computer knows the time */
    no_device();
    CHECK(!kb_clock_can_set() && !kb_clock_set(&c));
#ifndef _WIN32
    fake_device();
    CHECK(!kb_clock_can_set());
    char v[600];
    snprintf(v, sizeof v, "f() { echo \"clock $1\" >> '%s/clocklog'; }; f", ROOT);
    setenv("KIRABAKO_CMD_SETCLOCK", v, 1);
    kb_device_reset();
    CHECK(kb_clock_can_set());
    c = (kb_clock){ 2027, 2, 29, 8, 0 };
    CHECK(!kb_clock_set(&c));          /* no such day */
    c.day = 28;
    CHECK(kb_clock_set(&c));
    CHECK(strcmp(slurp("clocklog"), "clock 2027-02-28 08:00\n") == 0);
    unsetenv("KIRABAKO_CMD_SETCLOCK");
#endif
    no_device();
}

/* KB_SHOTS=<folder>: keep the pictures these tests end on */
static void shot(const char *name) {
    const char *dir = getenv("KB_SHOTS");
    char p[600];
    if (dir && snprintf(p, sizeof p, "%s/%s.png", dir, name) < (int)sizeof p) kb_png_write(p, g_last, KB_SCREEN_W, KB_SCREEN_H);
}
static uint32_t SYS[3000];
static void hold_sys(uint32_t k, int n) { while (n-- > 0) { SYS[SN] = k; S[SN++] = 0; } }

static void test_own_system(void) {
    fake_device();
    setenv("KIRABAKO_FAKE_TIME", "2026-12-23 22:35", 1);
    char data[400], v[600];
    snprintf(data, sizeof data, "%s/os2", ROOT);
    kb_platform_mkdirs(data);
    kb_hal *hal = kb_hal_headless();
    static uint32_t with[KB_SCREEN_W * KB_SCREEN_H];

    /* the home screen's title bar: another minute, another charge and the 24-hour style each change the picture */
    SN = 0; idle(20); run_os_script(hal, data);
    CHECK_EQ(os_current_scene(), OS_SCENE_MAIN);
    memcpy(with, g_last, sizeof with); shot("home-charging");
#define BAR_DIFFERS() (memcmp(with, g_last, sizeof(uint32_t) * KB_SCREEN_W * 17) != 0)
    SN = 0; idle(20); run_os_script(hal, data);
    CHECK(!BAR_DIFFERS());
    setenv("KIRABAKO_FAKE_TIME", "2026-12-23 22:36", 1);
    SN = 0; idle(20); run_os_script(hal, data);
    CHECK(BAR_DIFFERS());
    setenv("KIRABAKO_FAKE_TIME", "2026-12-23 22:35", 1);
    put_file("sys/class/power_supply/axp2202-battery/capacity", "8\n");
    put_file("sys/class/power_supply/axp2202-battery/status", "Discharging\n");
    kb_device_reset();
    SN = 0; idle(40); run_os_script(hal, data);
    CHECK(BAR_DIFFERS()); shot("home-low");
    put_file("sys/class/power_supply/axp2202-battery/capacity", "76\n");

    /* the volume keys do nothing here unless the system is all Kirabako's */
    kb_hal_headless_script_sys(hal, SYS, 3000);
    memset(SYS, 0, sizeof SYS);
    SN = 0; idle(5); hold_sys(KB_SYS_VOLUME_DOWN, 3); idle(5);
    run_os_script(hal, data);
    CHECK_EQ(os_settings_get()->master, 8);

    setenv("KIRABAKO_SYSTEM_KEYS", "1", 1);
    kb_device_reset();
    memset(SYS, 0, sizeof SYS);
    SN = 0; idle(5); hold_sys(KB_SYS_VOLUME_DOWN, 3); idle(5); hold_sys(KB_SYS_VOLUME_DOWN, 3); idle(10);
    run_os_script(hal, data);
    CHECK_EQ(os_settings_get()->master, 6); shot("volume");
    /* held: it repeats, and stops at the ends; brightness with MENU, which then does not count as a MENU press */
    memset(SYS, 0, sizeof SYS);
    SN = 0; idle(5); hold_sys(KB_SYS_VOLUME_UP, 120); idle(5);
    hold_sys(KB_SYS_MENU, 4); hold_sys(KB_SYS_MENU | KB_SYS_VOLUME_UP, 3); hold_sys(KB_SYS_MENU, 90); idle(3);
    hold_sys(KB_SYS_MENU | KB_SYS_VOLUME_UP, 3);
    run_os_script(hal, data);
    CHECK_EQ(os_settings_get()->master, 10);
    CHECK_EQ(os_settings_get()->brightness, 70); shot("brightness");
    CHECK(strcmp(slurp("sys/class/backlight/backlight/brightness"), "179\n") == 0);
    /* remembered: the next start puts the brightness back */
    put_file("sys/class/backlight/backlight/brightness", "10\n");
    kb_device_reset();
    memset(SYS, 0, sizeof SYS);
    SN = 0; idle(5); hold_sys(KB_SYS_MENU | KB_SYS_VOLUME_DOWN, 300);
    run_os_script(hal, data);
    CHECK_EQ(os_settings_get()->brightness, 3);
    /* no volume keys: HOME + up/down is the volume, HOME + left/right the brightness; HOME then does not go home */
    memset(SYS, 0, sizeof SYS);
    SN = 0; idle(5); hold_sys(KB_SYS_MENU, 4); hold_sys(KB_SYS_MENU | KB_SYS_SOUND_DOWN, 3); hold_sys(KB_SYS_MENU, 4);
    hold_sys(KB_SYS_MENU | KB_SYS_SOUND_DOWN, 3); hold_sys(KB_SYS_MENU, 4); hold_sys(KB_SYS_MENU | KB_SYS_LIGHT_UP, 3); hold_sys(KB_SYS_MENU, 90); idle(3);
    run_os_script(hal, data);
    CHECK_EQ(os_settings_get()->master, 8);
    CHECK_EQ(os_settings_get()->brightness, 10);

    /* MENU held in a program goes home; a short press does not */
    memset(SYS, 0, sizeof SYS);
    SN = 0; tap(B(A)); idle(4); tap(B(A)); idle(4); tap(B(A)); idle(30);   /* Library, first folder, first program */
    hold_sys(KB_SYS_MENU, 20); idle(20);
    run_os_script(hal, data);
    CHECK(saw(OS_SCENE_APP)); CHECK_EQ(os_current_scene(), OS_SCENE_APP);
    memset(SYS, 0, sizeof SYS);
    SN = 0; idle(5); tap(B(A)); idle(4); tap(B(A)); idle(4); tap(B(A)); idle(30);
    hold_sys(KB_SYS_MENU, 80); idle(20);
    run_os_script(hal, data);
    CHECK(saw(OS_SCENE_APP)); CHECK(os_current_scene() != OS_SCENE_APP);

    /* battery low: a notice, once */
    put_file("sys/class/power_supply/axp2202-battery/capacity", "9\n");
    kb_device_reset();
    memset(SYS, 0, sizeof SYS);
    SN = 0; idle(150); run_os_script(hal, data);
    shot("battery-low");

    /* Settings > Device > Date and time */
#ifndef _WIN32
    snprintf(v, sizeof v, "f() { echo \"$1\" > '%s/clockset'; }; f", ROOT);
    setenv("KIRABAKO_CMD_SETCLOCK", v, 1);
    put_file("sys/class/power_supply/axp2202-battery/capacity", "76\n");
    unsetenv("KIRABAKO_FRONTEND_NAME");
    kb_device_reset();
    SN = 0;
    taps(B(RIGHT), 2); tap(B(A)); taps(B(DOWN), 4); tap(B(A)); idle(3);
    run_os_script(hal, data);
    CHECK_EQ(os_current_scene(), OS_SCENE_DEVICE); shot("device");
    SN = 0;
    taps(B(RIGHT), 2); tap(B(A)); taps(B(DOWN), 4); tap(B(A));
    tap(B(DOWN)); tap(B(A));                         /* Date and time */
    tap(B(RIGHT)); tap(B(DOWN));                     /* 2027 */
    taps(B(LEFT), 10); tap(B(DOWN));                 /* December -> February */
    taps(B(RIGHT), 5); tap(B(DOWN));                 /* 23 -> 28 */
    taps(B(RIGHT), 3); tap(B(DOWN));                 /* 22 -> 1 */
    taps(B(LEFT), 36);                               /* 35 -> 59 */
    idle(3);
    int before = SN;
    run_os_script(hal, data);
    CHECK_EQ(os_current_scene(), OS_SCENE_CLOCK); shot("clock");
    SN = before; tap(B(A)); idle(3);
    run_os_script(hal, data);
    CHECK_EQ(os_current_scene(), OS_SCENE_DEVICE);
    CHECK(slurp("clockset") && strcmp(slurp("clockset"), "2027-02-28 01:59\n") == 0);
    unsetenv("KIRABAKO_CMD_SETCLOCK");
#endif
    /* what the launcher has to say is shown at the start */
    setenv("KIRABAKO_NOTICE", "Kirabako was updated.", 1);
    SN = 0; idle(5); run_os_script(hal, data);
    CHECK(os_modal_active()); shot("notice");
    unsetenv("KIRABAKO_NOTICE");
    SN = 0; taps(B(RIGHT), 2); tap(B(A)); taps(B(DOWN), 3); tap(B(A)); idle(3);
    run_os_script(hal, data); shot("display");
    kb_hal_headless_script_sys(hal, NULL, 0);
    unsetenv("KIRABAKO_SYSTEM_KEYS"); unsetenv("KIRABAKO_FAKE_TIME");
    no_device();
    (void)v;
}

/* ------------------------------------------------------------------ Linux backend end to end */
#ifdef __linux__
static void test_linuxdev_end_to_end(void) {
    char empty[400];
    snprintf(empty, sizeof empty, "%s/no-input", ROOT[0] ? ROOT : "/tmp");
    kb_platform_mkdirs(empty);
    setenv("KIRABAKO_FBDEV", "mem:720x720", 1);
    setenv("KIRABAKO_INPUT_DIR", empty, 1);
    setenv("KIRABAKO_ALSA_DEVICE", "kirabako-test-no-such-device", 1);
    os_config oc = { .data_dir = NULL };
    kb_config cfg = kb_config_default(kb_hal_linuxdev());
    cfg.max_frames = 150;
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    cfg.hooks.frame = frame_hook;
    kb_app app = os_app(&oc);
    CHECK_EQ(kb_run(&app, &cfg), 0);
    CHECK_EQ(kb_get_stats()->failed_frames, 0);
    CHECK_EQ(kb_hal_linuxdev_pad_count(), 0);
    int w, h, stride;
    kb_fb_format f;
    const uint8_t *fb = kb_hal_linuxdev_fb(&w, &h, &stride, &f);
    CHECK(fb != NULL);
    CHECK_EQ(w, 720); CHECK_EQ(h, 720);
    CHECK_EQ(kb_display_layout()->integer_scale, 3);
    /* the framebuffer holds exactly the last console frame at 3x */
    int bad = 0;
    for (int y = 0; y < 720; y++)
        for (int x = 0; x < 720; x++)
            if (get(fb, stride, 4, x, y) != (g_last[(y / 3) * 240 + x / 3] & 0xFFFFFFu)) bad++;
    CHECK_EQ(bad, 0);
    /* a bad spec is refused cleanly */
    setenv("KIRABAKO_FBDEV", "mem:banana", 1);
    cfg.max_frames = 5;
    app = os_app(&oc);
    CHECK(kb_run(&app, &cfg) != 0);
    setenv("KIRABAKO_FBDEV", "/nonexistent/fb9", 1);
    app = os_app(&oc);
    CHECK(kb_run(&app, &cfg) != 0);
    unsetenv("KIRABAKO_FBDEV"); unsetenv("KIRABAKO_INPUT_DIR"); unsetenv("KIRABAKO_ALSA_DEVICE");
}
#endif

int main(void) {
    RUN(test_fb_formats_and_sizes);
    RUN(test_fb_orientation);
    RUN(test_padmaps);
    RUN(test_joysticks_and_kinds);
    RUN(test_fb_present_diff);
    RUN(test_padmap_overrides);
    RUN(test_kirabako_buttons);
    RUN(test_device_services);
    RUN(test_os_device_page);
    RUN(test_clock);
    RUN(test_own_system);
#ifdef __linux__
    RUN(test_linuxdev_end_to_end);
#endif
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", ROOT);
    if (ROOT[0] && system(cmd) != 0) {}
    TEST_MAIN_END();
}

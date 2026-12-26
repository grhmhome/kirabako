/* Kirabako — building blocks for running directly on Linux handhelds (no SDL, no GPU):
 * the framebuffer converter and the gamepad mapper are portable C (tested on every host);
 * kb_hal_linuxdev() is the Linux backend that uses them with /dev/fb0, evdev and ALSA. */
#ifndef KIRABAKO_KB_HANDHELD_H
#define KIRABAKO_KB_HANDHELD_H

#include "kb_hal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------ framebuffer */
/* Pixel layout of a Linux framebuffer (from fb_var_screeninfo). bpp 16, 24 or 32. */
typedef struct kb_fb_format {
    int bpp;
    int r_off, r_len, g_off, g_len, b_off, b_len;
    uint32_t opaque;   /* bits set in every pixel: the alpha of a 32-bit screen whose layer is blended by the display */
} kb_fb_format;

/* Draw the console picture into a framebuffer page of out_w × out_h pixels (stride in bytes).
 * Only the square picture area of `layout` is written; borders are left as they are (clear them
 * once with kb_fb_clear). argb: 240×240 resolved console pixels. */
void kb_fb_present(const uint32_t *argb, const kb_layout *layout, kb_orientation o, const kb_fb_format *f,
                   uint8_t *dst, int stride);
/* The same, but skips framebuffer rows whose console line is unchanged since this page last showed it. prev holds
 * KB_SCREEN_W × KB_SCREEN_H words (the lines this page shows, in picture order) and is updated; start it with
 * values that cannot match (kb_fb_prev_reset) whenever the page's contents are unknown. Returns rows written. */
int  kb_fb_present_diff(const uint32_t *argb, uint32_t *prev, const kb_layout *layout, kb_orientation o,
                        const kb_fb_format *f, uint8_t *dst, int stride);
/* Marks every line of prev as unknown (an ARGB value with zero alpha, which the console never produces). */
void kb_fb_prev_reset(uint32_t *prev);
void kb_fb_clear(const kb_fb_format *f, uint8_t *dst, int stride, int w, int h);
/* Pack one 0xAARRGGBB colour for this format. */
uint32_t kb_fb_pack(const kb_fb_format *f, uint32_t argb);

/* ------------------------------------------------------------ gamepads (evdev) */
#define KB_PAD_MAX_CODES 24

/* What a physical button does. HOME presses START+SELECT together (hold it to return to the OS). */
enum { KB_PADACT_NONE = 0, KB_PADACT_BUTTON, KB_PADACT_HOME };

typedef struct kb_padmap {
    char name[32];                          /* table name, for logs */
    int  ncodes;
    struct { int code; int action; kb_button button; } keys[KB_PAD_MAX_CODES];
    int  stick_x, stick_y;                  /* ABS codes of the stick that doubles as a D-pad, -1 = none */
} kb_padmap;

/* Anbernic H700 internal pad ("Deeplay-keys", "ANBERNIC-keys", "...RG...Controller"):
 * A=304 B=305 Y=306 X=307 L1=308 R1=309 SELECT=310 START=311 L2=314 R2=315, hat D-pad, left stick ABS 2/3
 * (as KNULLI configures it). MENU=312 is left to the system's hotkeys (MENU + volume = brightness). */
void kb_padmap_anbernic_h700(kb_padmap *m);
/* The Kirabako handheld's own buttons ("Kirabako buttons", platform/raspberry-pi/handheld): A=304 B=305 C=306
 * L=310 R=311 SELECT=314 START=315, D-pad 544..547. HOME=316 is a system key like the Anbernic's MENU. */
void kb_padmap_kirabako(kb_padmap *m);
/* The code of a built-in pad's HOME/MENU button, or 0: only where the map leaves it alone (a pad.cfg may use it). */
int  kb_padmap_menu_code(const kb_padmap *m);
/* HOME + D-pad: up and down are the volume, left and right the brightness (KB_SYS_SOUND_*, KB_SYS_LIGHT_*). Call it
 * once a frame with the buttons and KB_SYS_* keys held; *eaten (0 at first) remembers the directions to keep from the
 * game until they are let go. Returns the buttons for the game. */
kb_buttons kb_home_dpad(kb_buttons b, uint32_t *sys, kb_buttons *eaten);
/* Standard Linux gamepad codes (USB/Bluetooth pads): SOUTH=A EAST=B NORTH/WEST=C, TL/TL2=L,
 * TR/TR2=R, SELECT, START, MODE=home, hat or ABS_X/ABS_Y. */
void kb_padmap_generic(kb_padmap *m);
/* Generic USB joysticks / HID gamepads that report BTN_TRIGGER.. instead of the standard gamepad codes (most
 * cheap SNES-style pads): 288=X→C 289=A 290=B 291=Y→C 292=L 293=R 294=L 295=R 296=SELECT 297=START,
 * D-pad on ABS_X/ABS_Y (any range) or a hat. Buttons follow the printed labels. */
void kb_padmap_joystick(kb_padmap *m);
/* Keyboard (spec §5 keys): arrows, Z=A X=B C=C A=L S=R Enter=START RightShift/Backspace=SELECT, Escape=home. */
void kb_padmap_keyboard(kb_padmap *m);
/* What an input device is, from its evdev capability bits (EVIOCGBIT for EV_KEY and EV_ABS, as arrays of
 * unsigned long; abs may be NULL). Keyboards need Z and Enter; anything else is ignored (power keys, lids...). */
enum { KB_INPUT_IGNORE = -1, KB_INPUT_KEYBOARD = 0, KB_INPUT_GAMEPAD = 1, KB_INPUT_JOYSTICK = 2 };
int  kb_input_kind(const unsigned long *keys, size_t key_longs, const unsigned long *abs, size_t abs_longs);
/* Which table a device gets, from its kind (KB_INPUT_*) and evdev name. */
void kb_padmap_for_device(const char *dev_name, int kind, kb_padmap *m);
/* Override entries from text lines "304=A" ("code=A|B|C|L|R|START|SELECT|UP|DOWN|LEFT|RIGHT|HOME|NONE",
 * '#' comments, "stick=2,3"). Returns entries applied, or -1 with err filled on a bad line. */
int kb_padmap_parse(kb_padmap *m, const char *text, size_t len, char *err, size_t errlen);

typedef struct kb_pad_state {
    kb_buttons keys;        /* from EV_KEY */
    int        hat_x, hat_y;
    int        stick_x, stick_y;            /* -1, 0, 1 after the dead zone */
    int        abs_min[2], abs_max[2];      /* range of stick_x/stick_y (from EVIOCGABS); 0,0 = unknown */
    bool       home;
} kb_pad_state;

/* Feed one evdev event (type/code/value as in struct input_event). */
void       kb_pad_event(kb_pad_state *s, const kb_padmap *m, int type, int code, int value);
kb_buttons kb_pad_buttons(const kb_pad_state *s);

/* ------------------------------------------------------------ Linux backend */
#ifdef __linux__
/* /dev/fb0 (or $KIRABAKO_FBDEV; "mem:720x720" = in-memory, for tests), every gamepad/keyboard under /dev/input (or $KIRABAKO_INPUT_DIR),
 * ALSA "default" through libasound loaded at run time (silent if missing).
 * Pad overrides are read from $KIRABAKO_PADMAP if set; KIRABAKO_PAD_PROFILE=anbernic-h700 gives every
 * built-in (host-bus) gamepad the Anbernic table whatever its name. SIGTERM/SIGINT request a clean quit. */
kb_hal *kb_hal_linuxdev(void);
/* The page on screen, for tests: NULL when closed. An in-memory page stays readable after kb_run returns. */
const uint8_t *kb_hal_linuxdev_fb(int *w, int *h, int *stride, kb_fb_format *fmt);
int kb_hal_linuxdev_pad_count(void);
#endif

#ifdef __cplusplus
}
#endif
#endif

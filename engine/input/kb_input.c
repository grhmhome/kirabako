/* Kirabako — controller state, edges, auto-repeat, event queue. */
#include "kirabako/kb_input.h"

#include <ctype.h>
#include <string.h>

#define EVQ 64

static struct {
    kb_buttons cur, prev;
    int        held[KB_BTN_COUNT];
    int        delay, rate;
    uint32_t   frame;
    kb_input_event q[EVQ];
    int        qn, qr;
} I = { .delay = 18, .rate = 5 };

static const char *const g_names[KB_BTN_COUNT] = {
    "UP", "DOWN", "LEFT", "RIGHT", "A", "B", "C", "L", "R", "START", "SELECT"
};

void kb_input_reset(void) {
    int d = I.delay, r = I.rate;
    memset(&I, 0, sizeof I);
    I.delay = d; I.rate = r;
}

void kb_input_set_repeat(int delay, int rate) {
    I.delay = delay < 1 ? 1 : delay;
    I.rate = rate < 1 ? 1 : rate;
}

void kb_input_update(kb_buttons now) {
    now &= (kb_buttons)((1u << KB_BTN_COUNT) - 1);
    /* A physical D-pad cannot press opposite directions; a keyboard can. Cancel both. */
    if ((now & KB_BTN_MASK(KB_BTN_UP)) && (now & KB_BTN_MASK(KB_BTN_DOWN)))
        now &= (kb_buttons)~(KB_BTN_MASK(KB_BTN_UP) | KB_BTN_MASK(KB_BTN_DOWN));
    if ((now & KB_BTN_MASK(KB_BTN_LEFT)) && (now & KB_BTN_MASK(KB_BTN_RIGHT)))
        now &= (kb_buttons)~(KB_BTN_MASK(KB_BTN_LEFT) | KB_BTN_MASK(KB_BTN_RIGHT));
    I.prev = I.cur;
    I.cur = now;
    I.frame++;
    I.qn = I.qr = 0;
    for (int b = 0; b < KB_BTN_COUNT; b++) {
        bool down = (now >> b) & 1, was = (I.prev >> b) & 1;
        I.held[b] = down ? I.held[b] + 1 : 0;
        if (down != was && I.qn < EVQ) I.q[I.qn++] = (kb_input_event){ (uint8_t)b, down, I.frame };
    }
}

static bool valid(kb_button b) { return (int)b >= 0 && b < KB_BTN_COUNT; }
bool kb_btn(kb_button b) { return valid(b) && ((I.cur >> b) & 1); }
bool kb_btnp(kb_button b) { return valid(b) && ((I.cur >> b) & 1) && !((I.prev >> b) & 1); }
bool kb_btnr(kb_button b) { return valid(b) && !((I.cur >> b) & 1) && ((I.prev >> b) & 1); }
int  kb_btn_held_frames(kb_button b) { return valid(b) ? I.held[b] : 0; }
kb_buttons kb_input_state(void) { return I.cur; }

static uint32_t g_system_keys;
uint32_t kb_system_keys(void) { return g_system_keys; }
void kb_system_keys_update(uint32_t now) { g_system_keys = now; }

bool kb_btn_repeat(kb_button b) {
    if (!valid(b)) return false;
    int h = I.held[b];
    if (h == 1) return true;
    return h > I.delay && ((h - I.delay - 1) % I.rate) == 0;
}

bool kb_input_next_event(kb_input_event *ev) {
    if (!ev || I.qr >= I.qn) return false;
    *ev = I.q[I.qr++];
    return true;
}

const char *kb_button_name(kb_button b) { return valid(b) ? g_names[b] : "?"; }

int kb_button_from_name(const char *n) {
    if (!n) return -1;
    for (int b = 0; b < KB_BTN_COUNT; b++) {
        const char *a = g_names[b], *p = n;
        while (*a && *p && toupper((unsigned char)*p) == *a) { a++; p++; }
        if (!*a && !*p) return b;
    }
    return -1;
}

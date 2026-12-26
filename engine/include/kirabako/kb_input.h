/* Kirabako — controller input (D-pad, A, B, C, L, R, Start, Select). */
#ifndef KIRABAKO_KW_INPUT_H
#define KIRABAKO_KW_INPUT_H

#include "kb_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum kb_button {
    KB_BTN_UP = 0, KB_BTN_DOWN, KB_BTN_LEFT, KB_BTN_RIGHT,
    KB_BTN_A, KB_BTN_B, KB_BTN_C, KB_BTN_L, KB_BTN_R,
    KB_BTN_START, KB_BTN_SELECT,
    KB_BTN_COUNT
} kb_button;

typedef uint16_t kb_buttons;   /* bitmask, bit n = button n */
#define KB_BTN_MASK(b) ((kb_buttons)(1u << (b)))

bool kb_btn(kb_button b);          /* held this frame */
bool kb_btnp(kb_button b);         /* went down this frame */
bool kb_btnr(kb_button b);         /* went up this frame */
bool kb_btn_repeat(kb_button b);   /* went down this frame, or auto-repeat tick while held */
int  kb_btn_held_frames(kb_button b);
kb_buttons kb_input_state(void);

void kb_input_set_repeat(int delay_frames, int rate_frames);   /* default 18, 5 */

typedef struct kb_input_event { uint8_t button; bool down; uint32_t frame; } kb_input_event;
bool kb_input_next_event(kb_input_event *ev);   /* drains this frame's queue */

const char *kb_button_name(kb_button b);
int         kb_button_from_name(const char *name);   /* -1 if unknown */

/* Engine-internal: feed the raw state once per update tick. */
void kb_input_update(kb_buttons now);
/* The console's own keys (KB_SYS_* in kb_hal.h) held this frame; always 0 where another system looks after them. */
uint32_t kb_system_keys(void);
void kb_system_keys_update(uint32_t now);   /* called by the core loop */
void kb_input_reset(void);

#ifdef __cplusplus
}
#endif
#endif

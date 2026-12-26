/* Kirabako Studio: the UI layer. microui lays out and handles the widgets; this file feeds it input, gives it the
 * Studio's look, scales it for the screen (Retina: everything is laid out in real pixels, sizes × scale), draws
 * its output into an st_canvas, and adds two things microui does not have: palette images (sprites, tiles) and a
 * register of where each labelled button was drawn, so scripted tests can click them by name. */
#ifndef ST_UI_H
#define ST_UI_H
#include <stdbool.h>
#include <stdint.h>
#include "microui.h"
#include "st_canvas.h"
#include "st_font.h"

#define ST_UI_MAX_REG    1024

typedef struct st_ui {
    mu_Context mu;
    st_font *font, *font_big, *font_mono;
    float scale;
    struct st_ui_img { size_t at; int w, h; uint32_t pal[5]; bool checker; } *img;   /* this frame's (grown as needed) */
    int nimg, cap_img;
    char pending[1024];         /* typed text not yet given to microui (it takes at most 31 bytes a frame) */
    uint8_t *pixels;            /* this frame's images, copied: an edit later in the frame cannot pull them away */
    size_t npixels, cap_pixels;
    struct { size_t at; int w, h; } full[4];   /* this frame's full-colour images (the game in Play in editor) */
    int nfull;
    uint32_t *fullpx;
    size_t nfullpx, cap_fullpx;
    struct { char label[64]; st_rect r; } reg[ST_UI_MAX_REG];
    int nreg;
} st_ui;

/* fonts come from font_dir (FiraSans-Regular.ttf, FiraSans-Medium.ttf); NULL if they cannot be loaded */
st_ui *st_ui_create(const char *font_dir, float scale);
void   st_ui_destroy(st_ui *ui);
int    st_ui_px(const st_ui *ui, int points);   /* points → pixels at the current scale */

/* input, in canvas pixels */
void st_ui_mouse_move(st_ui *ui, int x, int y);
void st_ui_mouse_button(st_ui *ui, int x, int y, int button, bool down);   /* button: MU_MOUSE_* */
void st_ui_scroll(st_ui *ui, int dy);
void st_ui_key(st_ui *ui, int mu_key, bool down);
void st_ui_text(st_ui *ui, const char *utf8);   /* any length; handed on over the next frames */
bool st_ui_text_pending(const st_ui *ui);

void st_ui_begin(st_ui *ui);
void st_ui_end(st_ui *ui, st_canvas *c);       /* finishes the frame and draws it */

/* widgets on top of microui */
int  st_button(st_ui *ui, const char *label);                   /* registered under its label */
int  st_button_on(st_ui *ui, const char *label, bool selected); /* drawn highlighted when selected */
void st_image(st_ui *ui, mu_Rect r, const uint8_t *idx, int w, int h, const uint32_t pal[5], bool checker);
void st_image_argb(st_ui *ui, mu_Rect r, const uint32_t *px, int w, int h);   /* copied: px may go away */
void st_swatch(st_ui *ui, mu_Rect r, uint32_t rgb, bool selected);
void st_heading(st_ui *ui, const char *text);                   /* a line of larger text */
/* The bottom right corner of a window that can be dragged larger or smaller: draws its mark. Call before mu_end_window */
void st_grip(st_ui *ui, const char *name);
void st_ui_register(st_ui *ui, const char *label, mu_Rect r);

/* where the button labelled `label` was drawn in the last frame (for tests); false if it was not */
bool st_ui_find(const st_ui *ui, const char *label, st_rect *out);
#endif

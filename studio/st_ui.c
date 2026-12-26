/* Kirabako Studio: UI layer (see st_ui.h). */
#include "st_ui.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ST_ICON_IMAGE 1000   /* icon ids from here on are entries of ui->img */
#define ST_ICON_FULL  900    /* ... and from here, of ui->full */

static int text_width(mu_Font font, const char *str, int len) { return st_font_width((st_font *)font, str, len); }
static int text_height(mu_Font font) { return st_font_height((st_font *)font); }

static mu_Color hex(uint32_t rgb) { return mu_color((int)(rgb >> 16) & 255, (int)(rgb >> 8) & 255, (int)rgb & 255, 255); }

static void theme(st_ui *ui) {
    mu_Style *s = ui->mu.style;
    s->colors[MU_COLOR_TEXT] = hex(0xE8E6F0);
    s->colors[MU_COLOR_BORDER] = hex(0x3A3848);
    s->colors[MU_COLOR_WINDOWBG] = hex(0x1D1C25);
    s->colors[MU_COLOR_TITLEBG] = hex(0x26242F);
    s->colors[MU_COLOR_TITLETEXT] = hex(0xF2F0F8);
    s->colors[MU_COLOR_PANELBG] = hex(0x22212B);
    s->colors[MU_COLOR_BUTTON] = hex(0x34323F);
    s->colors[MU_COLOR_BUTTONHOVER] = hex(0x423F52);
    s->colors[MU_COLOR_BUTTONFOCUS] = hex(0x6B4FA8);
    s->colors[MU_COLOR_BASE] = hex(0x2A2834);
    s->colors[MU_COLOR_BASEHOVER] = hex(0x312F3D);
    s->colors[MU_COLOR_BASEFOCUS] = hex(0x3A3748);
    s->colors[MU_COLOR_SCROLLBASE] = hex(0x26242F);
    s->colors[MU_COLOR_SCROLLTHUMB] = hex(0x4A4760);
    s->font = ui->font;
    s->size = mu_vec2(st_ui_px(ui, 68), st_font_height(ui->font));
    s->padding = st_ui_px(ui, 6);
    s->spacing = st_ui_px(ui, 4);
    s->indent = st_ui_px(ui, 18);
    s->title_height = st_font_height(ui->font) + st_ui_px(ui, 10);
    s->scrollbar_size = st_ui_px(ui, 10);
    s->thumb_size = st_ui_px(ui, 8);
}

int st_ui_px(const st_ui *ui, int points) {
    int p = (int)((float)points * ui->scale + 0.5f);
    return points > 0 && p < 1 ? 1 : p;
}

st_ui *st_ui_create(const char *font_dir, float scale) {
    if (scale < 0.5f) scale = 0.5f;
    if (scale > 4.0f) scale = 4.0f;
    st_ui *ui = calloc(1, sizeof *ui);
    if (!ui) return NULL;
    ui->scale = scale;
    char path[1024];
    snprintf(path, sizeof path, "%s/FiraSans-Regular.ttf", font_dir ? font_dir : ".");
    ui->font = st_font_load(path, 15.0f * scale);
    snprintf(path, sizeof path, "%s/FiraSans-Medium.ttf", font_dir ? font_dir : ".");
    ui->font_big = st_font_load(path, 20.0f * scale);
    snprintf(path, sizeof path, "%s/DejaVuSansMono.ttf", font_dir ? font_dir : ".");
    ui->font_mono = st_font_load(path, 14.0f * scale);
    if (!ui->font || !ui->font_big || !ui->font_mono) { st_ui_destroy(ui); return NULL; }
    mu_init(&ui->mu);
    ui->mu.text_width = text_width;
    ui->mu.text_height = text_height;
    theme(ui);
    return ui;
}

void st_ui_destroy(st_ui *ui) {
    if (!ui) return;
    st_font_free(ui->font);
    st_font_free(ui->font_big);
    st_font_free(ui->font_mono);
    free(ui->pixels);
    free(ui->img);
    free(ui->fullpx);
    free(ui);
}

void st_ui_mouse_move(st_ui *ui, int x, int y) { mu_input_mousemove(&ui->mu, x, y); }
void st_ui_mouse_button(st_ui *ui, int x, int y, int b, bool down) {
    if (down) mu_input_mousedown(&ui->mu, x, y, b);
    else mu_input_mouseup(&ui->mu, x, y, b);
}
void st_ui_scroll(st_ui *ui, int dy) { mu_input_scroll(&ui->mu, 0, dy); }
void st_ui_key(st_ui *ui, int k, bool down) {
    if (down) mu_input_keydown(&ui->mu, k);
    else mu_input_keyup(&ui->mu, k);
}
void st_ui_text(st_ui *ui, const char *t) {
    size_t have = strlen(ui->pending), add = strlen(t);
    if (have + add >= sizeof ui->pending) add = sizeof ui->pending - 1 - have;
    while (add > 0 && (t[add] & 0xC0) == 0x80) add--;   /* never split a character */
    memcpy(ui->pending + have, t, add);
    ui->pending[have + add] = 0;
}
bool st_ui_text_pending(const st_ui *ui) { return ui->pending[0] != 0; }

void st_ui_begin(st_ui *ui) {
    ui->nimg = 0;
    ui->npixels = 0;
    ui->nfull = 0;
    ui->nfullpx = 0;
    ui->nreg = 0;
    if (ui->pending[0]) {   /* as much typed text as microui takes in one frame, whole characters only */
        size_t room = sizeof ui->mu.input_text - 1 - strlen(ui->mu.input_text), n = strlen(ui->pending);
        if (n > room) {
            n = room;
            while (n > 0 && (ui->pending[n] & 0xC0) == 0x80) n--;
        }
        char piece[sizeof ui->mu.input_text];
        memcpy(piece, ui->pending, n);
        piece[n] = 0;
        if (n) mu_input_text(&ui->mu, piece);
        memmove(ui->pending, ui->pending + n, strlen(ui->pending + n) + 1);
    }
    mu_begin(&ui->mu);
}

static void draw_icon(st_ui *ui, st_canvas *c, int id, mu_Rect r, mu_Color col) {
    uint32_t argb = ((uint32_t)col.a << 24) | ((uint32_t)col.r << 16) | ((uint32_t)col.g << 8) | col.b;
    if (id >= ST_ICON_FULL && id - ST_ICON_FULL < ui->nfull) {
        int i = id - ST_ICON_FULL;
        st_canvas_argb(c, (st_rect){ r.x, r.y, r.w, r.h }, ui->fullpx + ui->full[i].at, ui->full[i].w, ui->full[i].h);
        return;
    }
    if (id >= ST_ICON_IMAGE && id - ST_ICON_IMAGE < ui->nimg) {
        int i = id - ST_ICON_IMAGE;
        st_canvas_indexed(c, (st_rect){ r.x, r.y, r.w, r.h }, ui->pixels + ui->img[i].at, ui->img[i].w, ui->img[i].h,
                          ui->img[i].pal, ui->img[i].checker);
        return;
    }
    int s = (r.w < r.h ? r.w : r.h) / 2, cx = r.x + r.w / 2, cy = r.y + r.h / 2, t = st_ui_px(ui, 2);
    switch (id) {
    case MU_ICON_CLOSE:
        for (int k = -s / 2; k <= s / 2; k++) {
            st_canvas_fill(c, (st_rect){ cx + k - t / 2, cy + k - t / 2, t, t }, argb);
            st_canvas_fill(c, (st_rect){ cx + k - t / 2, cy - k - t / 2, t, t }, argb);
        }
        break;
    case MU_ICON_CHECK:
        for (int k = 0; k <= s / 3; k++) st_canvas_fill(c, (st_rect){ cx - s / 2 + k, cy + k - t / 2, t, t }, argb);
        for (int k = 0; k <= s * 2 / 3; k++) st_canvas_fill(c, (st_rect){ cx - s / 6 + k, cy + s / 3 - k - t / 2, t, t }, argb);
        break;
    case MU_ICON_COLLAPSED:   /* ▸ */
        for (int k = 0; k < s / 2 + 1; k++) st_canvas_fill(c, (st_rect){ cx - s / 4 + k, cy - s / 2 + k, 1, s - 2 * k }, argb);
        break;
    case MU_ICON_EXPANDED:    /* ▾ */
        for (int k = 0; k < s / 2 + 1; k++) st_canvas_fill(c, (st_rect){ cx - s / 2 + k, cy - s / 4 + k, s - 2 * k, 1 }, argb);
        break;
    default: break;
    }
}

void st_ui_end(st_ui *ui, st_canvas *c) {
    mu_end(&ui->mu);
    st_canvas_noclip(c);
    st_canvas_fill(c, (st_rect){ 0, 0, c->w, c->h }, 0xFF17161E);
    mu_Command *cmd = NULL;
    while (mu_next_command(&ui->mu, &cmd)) {
        switch (cmd->type) {
        case MU_COMMAND_CLIP: {
            mu_Rect r = cmd->clip.rect;
            st_canvas_clip(c, (st_rect){ r.x, r.y, r.w, r.h });
            break;
        }
        case MU_COMMAND_RECT: {
            mu_Rect r = cmd->rect.rect;
            mu_Color k = cmd->rect.color;
            st_canvas_fill(c, (st_rect){ r.x, r.y, r.w, r.h }, ((uint32_t)k.a << 24) | ((uint32_t)k.r << 16) | ((uint32_t)k.g << 8) | k.b);
            break;
        }
        case MU_COMMAND_TEXT: {
            mu_Color k = cmd->text.color;
            st_font_draw((st_font *)cmd->text.font, c, cmd->text.pos.x, cmd->text.pos.y, cmd->text.str, -1,
                         ((uint32_t)k.a << 24) | ((uint32_t)k.r << 16) | ((uint32_t)k.g << 8) | k.b);
            break;
        }
        case MU_COMMAND_ICON: draw_icon(ui, c, cmd->icon.id, cmd->icon.rect, cmd->icon.color); break;
        default: break;
        }
    }
    st_canvas_noclip(c);
}

void st_ui_register(st_ui *ui, const char *label, mu_Rect r) {
    if (ui->nreg >= ST_UI_MAX_REG || !label) return;
    snprintf(ui->reg[ui->nreg].label, sizeof ui->reg[0].label, "%s", label);
    ui->reg[ui->nreg].r = (st_rect){ r.x, r.y, r.w, r.h };
    ui->nreg++;
}

bool st_ui_find(const st_ui *ui, const char *label, st_rect *out) {
    for (int i = 0; i < ui->nreg; i++) {
        if (!strcmp(ui->reg[i].label, label)) {
            if (out) *out = ui->reg[i].r;
            return true;
        }
    }
    return false;
}

/* microui ids come from the label; "Name##key" shows "Name" but is registered and identified by the whole text */
static int button(st_ui *ui, const char *label, bool selected) {
    mu_Context *ctx = &ui->mu;
    const char *shown_end = strstr(label, "##");
    int shown_len = shown_end ? (int)(shown_end - label) : (int)strlen(label);
    mu_Id id = mu_get_id(ctx, label, (int)strlen(label));
    mu_Rect r = mu_layout_next(ctx);
    mu_update_control(ctx, id, r, 0);
    int res = (ctx->mouse_pressed == MU_MOUSE_LEFT && ctx->focus == id) ? MU_RES_SUBMIT : 0;
    if (selected) mu_draw_rect(ctx, r, ctx->style->colors[MU_COLOR_BUTTONFOCUS]);
    else mu_draw_control_frame(ctx, id, r, MU_COLOR_BUTTON, 0);
    char shown[128];
    snprintf(shown, sizeof shown, "%.*s", shown_len, label);
    mu_draw_control_text(ctx, shown, r, MU_COLOR_TEXT, MU_OPT_ALIGNCENTER);
    st_ui_register(ui, label, r);
    return res;
}

int st_button(st_ui *ui, const char *label) { return button(ui, label, false); }
int st_button_on(st_ui *ui, const char *label, bool selected) { return button(ui, label, selected); }

void st_image(st_ui *ui, mu_Rect r, const uint8_t *idx, int w, int h, const uint32_t pal[5], bool checker) {
    if (!idx || w <= 0 || h <= 0) return;
    if (mu_check_clip(&ui->mu, r) == MU_CLIP_ALL) return;   /* scrolled out of view, or off the map's edge */
    if (ui->nimg >= ui->cap_img) {
        int nc = ui->cap_img ? ui->cap_img * 2 : 64;
        struct st_ui_img *ni = realloc(ui->img, (size_t)nc * sizeof *ni);
        if (!ni) return;
        ui->img = ni;
        ui->cap_img = nc;
    }
    size_t n = (size_t)w * (size_t)h;
    if (ui->npixels + n > ui->cap_pixels) {
        size_t nc = (ui->npixels + n) * 2;
        uint8_t *np = realloc(ui->pixels, nc);
        if (!np) return;
        ui->pixels = np;
        ui->cap_pixels = nc;
    }
    memcpy(ui->pixels + ui->npixels, idx, n);
    int i = ui->nimg++;
    ui->img[i].at = ui->npixels;
    ui->npixels += n;
    ui->img[i].w = w;
    ui->img[i].h = h;
    memcpy(ui->img[i].pal, pal, sizeof ui->img[i].pal);
    ui->img[i].checker = checker;
    mu_draw_icon(&ui->mu, ST_ICON_IMAGE + i, r, mu_color(255, 255, 255, 255));
}

void st_image_argb(st_ui *ui, mu_Rect r, const uint32_t *px, int w, int h) {
    if (ui->nfull >= 4 || !px || w <= 0 || h <= 0) return;
    size_t n = (size_t)w * (size_t)h;
    if (ui->nfullpx + n > ui->cap_fullpx) {
        size_t nc = (ui->nfullpx + n) * 2;
        uint32_t *np = realloc(ui->fullpx, nc * sizeof *np);
        if (!np) return;
        ui->fullpx = np;
        ui->cap_fullpx = nc;
    }
    memcpy(ui->fullpx + ui->nfullpx, px, n * sizeof *px);
    int i = ui->nfull++;
    ui->full[i].at = ui->nfullpx;
    ui->full[i].w = w;
    ui->full[i].h = h;
    ui->nfullpx += n;
    mu_draw_icon(&ui->mu, ST_ICON_FULL + i, r, mu_color(255, 255, 255, 255));
}

void st_swatch(st_ui *ui, mu_Rect r, uint32_t rgb, bool selected) {
    mu_Context *ctx = &ui->mu;
    if (selected) mu_draw_rect(ctx, r, hex(0xFFFFFF));
    int b = selected ? st_ui_px(ui, 3) : st_ui_px(ui, 1);
    if (!selected) mu_draw_rect(ctx, r, ctx->style->colors[MU_COLOR_BORDER]);
    mu_draw_rect(ctx, mu_rect(r.x + b, r.y + b, r.w - 2 * b, r.h - 2 * b), hex(rgb));
}

void st_heading(st_ui *ui, const char *text) {
    mu_Context *ctx = &ui->mu;
    int h = st_font_height(ui->font_big) + st_ui_px(ui, 6);
    mu_layout_row(ctx, 1, (int[]){ -1 }, h);
    mu_Rect r = mu_layout_next(ctx);
    mu_draw_text(ctx, ui->font_big, text, -1, mu_vec2(r.x, r.y + st_ui_px(ui, 3)), ctx->style->colors[MU_COLOR_TITLETEXT]);
}

void st_grip(st_ui *ui, const char *name) {
    mu_Context *ctx = &ui->mu;
    mu_Rect r = mu_get_current_container(ctx)->rect;
    int d = st_ui_px(ui, 2), gap = st_ui_px(ui, 4), sz = ctx->style->title_height;
    mu_Vec2 m = ctx->mouse_pos;
    bool on = m.x >= r.x + r.w - sz && m.x < r.x + r.w && m.y >= r.y + r.h - sz && m.y < r.y + r.h;
    mu_Color c = on ? mu_color(205, 185, 255, 255) : mu_color(140, 134, 165, 255);
    /* outside the scrolled part: its own clip */
    mu_Rect clip = mu_get_clip_rect(ctx);
    mu_pop_clip_rect(ctx);
    for (int row = 0; row < 3; row++)
        for (int k = 0; k <= row; k++)
            mu_draw_rect(ctx, mu_rect(r.x + r.w - gap * (k + 1) - d, r.y + r.h - gap * (3 - row) - d, d, d), c);
    mu_push_clip_rect(ctx, clip);
    st_ui_register(ui, name, mu_rect(r.x + r.w - sz, r.y + r.h - sz, sz, sz));
}

/* Kirabako simulator — debugger panel. */
#include "sim_panel.h"

#include <stdio.h>
#include <string.h>

enum { BG = 0, DIM = 1, MID = 2, ACC = 3, FG = 4 };

const kb_palette *sim_panel_palette(void) {
    static kb_palette p;
    static bool made;
    if (!made) { p = kb_palette_make("Debugger", 0x14142B, 0x2E2E5C, 0x6B6BB3, 0xF26DB5, 0xF4F4FF); made = true; }
    return &p;
}

bool sim_panel_init(sim_panel *p, const char *save_path) {
    memset(p, 0, sizeof *p);
    if (!kb_surface_wrap(&p->surf_storage, p->pixels, SIM_PANEL_W, SIM_PANEL_H, SIM_PANEL_W)) return false;
    p->surf = &p->surf_storage;
    if (save_path) snprintf(p->save_path, sizeof p->save_path, "%s", save_path);
    return true;
}

void sim_panel_shutdown(sim_panel *p) { p->surf = NULL; }

static void set_status(sim_panel *p, const char *msg) {
    snprintf(p->status, sizeof p->status, "%s", msg);
    p->status_frames = 180;
}

static void finish_rebind(sim_panel *p, kb_hal *hal) {
    p->rebinding = false;
    p->suppress_frames = 15;
    if (!hal->set_bindings || !hal->set_bindings(hal, p->pending, KB_BTN_COUNT)) { set_status(p, "REBIND FAILED"); return; }
    char buf[2048];
    int n = kb_keymap_format(p->pending, KB_BTN_COUNT, buf, sizeof buf);
    FILE *f = (n > 0 && p->save_path[0]) ? fopen(p->save_path, "wb") : NULL;
    if (f && fwrite(buf, 1, (size_t)n, f) == (size_t)n) { set_status(p, "SAVED KEYS"); kb_log(KB_LOG_INFO, "key bindings saved to %s", p->save_path); }
    else { set_status(p, "KEYS SET (NOT SAVED)"); kb_log(KB_LOG_WARN, "could not save key bindings to '%s'", p->save_path); }
    if (f) fclose(f);
}

static void host_hook(void *user, kb_hal *hal, kb_hal_input *in) {
    sim_panel *p = (sim_panel *)user;
    p->raw_buttons = in->buttons;
    if (in->host & KB_HOST_TOGGLE_PANEL) p->visible = !p->visible;
    if (in->host & KB_HOST_PANEL_PAGE) { p->visible = true; p->page = (p->page + 1) % SIM_PAGE_COUNT; }
    if ((in->host & KB_HOST_REBIND) && !p->rebinding) {
        p->visible = true; p->page = SIM_PAGE_INPUT; p->rebinding = true; p->rebind_step = 0;
        in->key_pressed[0] = '\0';
    }
    if ((in->host & KB_HOST_DROP) && in->dropped_path[0]) {
        snprintf(p->card_path, sizeof p->card_path, "%s", in->dropped_path);
        if (p->card_insert) p->card_insert(p->card_path);
        p->card_in = true;
        set_status(p, "CARD INSERTED");
    }
    if (in->host & KB_HOST_CARD) {
        if (p->card_in) { if (p->card_remove) p->card_remove(); p->card_in = false; set_status(p, "CARD REMOVED"); }
        else if (p->card_path[0]) { if (p->card_insert) p->card_insert(p->card_path); p->card_in = true; set_status(p, "CARD INSERTED"); }
        else set_status(p, "DROP A CARD FOLDER FIRST");
    }
    in->host &= ~(uint32_t)(KB_HOST_TOGGLE_PANEL | KB_HOST_PANEL_PAGE | KB_HOST_REBIND | KB_HOST_CARD | KB_HOST_DROP);
    if (p->rebinding) {
        in->buttons = 0;   /* the console sees nothing while keys are being assigned */
        if (in->key_pressed[0]) {
            if (!strcmp(in->key_pressed, "Escape")) { p->rebinding = false; p->suppress_frames = 15; set_status(p, "REBIND CANCELLED"); }
            else {
                p->pending[p->rebind_step].button = p->rebind_step;
                snprintf(p->pending[p->rebind_step].key, sizeof p->pending[p->rebind_step].key, "%s", in->key_pressed);
                if (++p->rebind_step >= KB_BTN_COUNT) finish_rebind(p, hal);
            }
        }
    } else if (p->suppress_frames > 0) {
        p->suppress_frames--;
        in->buttons = 0;
    }
    if (p->status_frames > 0) p->status_frames--;
}

/* ---------------------------------------------------------------- drawing */
static void header(const char *title, int page) {
    kb_rectfill(0, 0, SIM_PANEL_W, 11, DIM);
    kb_text(title, 3, 2, FG);
    char b[16];
    snprintf(b, sizeof b, "%d/%d", page + 1, SIM_PAGE_COUNT);
    kb_text(b, SIM_PANEL_W - kb_text_width(b) - 3, 2, MID);
    kb_vline(0, 0, SIM_PANEL_H - 1, MID);
}

static void kv(int y, const char *k, const char *v, kb_color vc) {
    kb_text(k, 5, y, MID);
    kb_text(v, 52, y, vc);
}

static void bar(int x, int y, int w, int h, float frac, kb_color c) {
    kb_rect(x, y, w, h, DIM);
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    if (frac > 0) kb_rectfill(x + 1, y + 1, (int)((w - 2) * frac + 0.5f), h - 2, c);
}

static const sim_panel *g_panel;   /* for the stats page's card line */

static void page_stats(const kb_present_opts *opts) {
    const kb_stats *st = kb_get_stats();
    char b[48];
    int y = 15;
    snprintf(b, sizeof b, "%.1f", st->fps); kv(y, "FPS", b, st->fps >= 55 || st->fps == 0 ? FG : ACC); y += 9;
    snprintf(b, sizeof b, "%.2f ms", st->frame_ms_avg); kv(y, "CPU", b, FG); y += 9;
    bar(52, y, 100, 6, (float)(st->frame_ms_avg / 16.667), st->frame_ms_avg > 16.667 ? ACC : MID); y += 9;
    snprintf(b, sizeof b, "%u", (unsigned)st->draw_calls); kv(y, "DRAW", b, FG); y += 9;
    snprintf(b, sizeof b, "%d", st->surfaces); kv(y, "SURF", b, FG); y += 9;
    if (st->rss_kb >= 0) snprintf(b, sizeof b, "%.1f MB", st->rss_kb / 1024.0);
    else snprintf(b, sizeof b, "n/a");
    kv(y, "MEM", b, FG); y += 9;
    snprintf(b, sizeof b, "%d/%d %s", st->audio_voices, KB_AUDIO_CHANNELS, st->audio_device ? (kb_audio_muted() ? "MUTE" : "") : "NO DEV");
    kv(y, "AUDIO", b, kb_audio_muted() || !st->audio_device ? ACC : FG); y += 9;
    bar(52, y, 100, 6, st->audio_peak / 32767.0f, MID); y += 11;

    /* game palette: real RGB shown as hex + index histogram (the panel itself cannot show game colours) */
    const kb_palette *gp = kb_palette_get();
    snprintf(b, sizeof b, "%.16s", gp->name); kv(y, "PALETTE", b, ACC); y += 10;
    uint32_t total = 0;
    for (int i = 0; i < KB_PALETTE_SIZE; i++) total += st->last_report.index_histogram[i];
    for (int i = 0; i < KB_PALETTE_SIZE; i++) {
        snprintf(b, sizeof b, "%d #%06X", i, (unsigned)kb_rgb_pack(gp->colors[i]));
        kb_text(b, 5, y, FG);
        bar(70, y, 82, 7, total ? (float)st->last_report.index_histogram[i] / (float)total : 0.0f, MID);
        y += 9;
    }
    y += 2;
    if (st->has_report) {
        snprintf(b, sizeof b, "%d/5 %s", st->last_report.unique_opaque, st->last_report.ok ? "OK" : "BAD");
        kv(y, "COLORS", b, st->last_report.ok ? FG : ACC); y += 9;
        snprintf(b, sizeof b, "%u px", (unsigned)st->last_report.transparent_pixels); kv(y, "TRANSP", b, FG); y += 9;
    }
    const kb_violation_log *v = kb_violations();
    snprintf(b, sizeof b, "%u %s", (unsigned)v->total, v->total ? kb_vsource_name(v->last_source) : "");
    kv(y, "VIOL", b, v->total ? ACC : FG); y += 9;
    snprintf(b, sizeof b, "%u", (unsigned)st->failed_frames); kv(y, "BADFRM", b, st->failed_frames ? ACC : FG); y += 11;
    snprintf(b, sizeof b, "%s %s R%d", kb_scale_mode_name(opts->scale_mode), kb_effect_name(opts->effect), 90 * (int)opts->orientation);
    kv(y, "DISPLAY", b, FG); y += 9;
    if (g_panel) {
        const char *base = strrchr(g_panel->card_path, '/');
        snprintf(b, sizeof b, "%.14s", g_panel->card_in ? (base ? base + 1 : g_panel->card_path) : "EMPTY");
        kv(y, "SD CARD", b, g_panel->card_in ? FG : MID);
    }
}

static void btn_box(int x, int y, int w, int h, bool down, const char *label) {
    if (down) kb_rectfill(x, y, w, h, ACC);
    else kb_rect(x, y, w, h, MID);
    kb_text_centered(label, x + w / 2 + 1, y + (h - 7) / 2, down ? BG : FG);
}

static void page_input(sim_panel *p, kb_hal *hal) {
    kb_buttons b = p->raw_buttons;
#define D(x) ((b >> KB_BTN_##x) & 1)
    /* controller diagram */
    kb_rect(8, 16, 144, 74, DIM);
    btn_box(12, 19, 30, 9, D(L), "L");
    btn_box(118, 19, 30, 9, D(R), "R");
    btn_box(28, 36, 11, 11, D(UP), "\x80");
    btn_box(28, 58, 11, 11, D(DOWN), "\x81");
    btn_box(17, 47, 11, 11, D(LEFT), "\x82");
    btn_box(39, 47, 11, 11, D(RIGHT), "\x83");
    btn_box(102, 52, 13, 13, D(A), "A");   /* A, B, C from left to right */
    btn_box(118, 42, 13, 13, D(B), "B");
    btn_box(134, 32, 13, 13, D(C), "C");
    btn_box(56, 74, 22, 9, D(SELECT), "SEL");
    btn_box(82, 74, 22, 9, D(START), "STA");
#undef D
    int y = 95;
    if (p->rebinding) {
        kb_rectfill(4, y, 152, 40, DIM);
        kb_text_centered("PRESS A KEY FOR", 80, y + 5, FG);
        kb_text_centered(kb_button_name((kb_button)p->rebind_step), 80, y + 16, ACC);
        kb_text_centered("ESC CANCELS", 80, y + 28, MID);
        y += 46;
    } else {
        kb_text("KEY BINDINGS  F4:REBIND", 5, y, MID);
        y += 10;
    }
    kb_keymap_entry e[64];
    int n = hal && hal->get_bindings ? hal->get_bindings(hal, e, 64) : kb_keymap_defaults(e, 64);
    for (int btn = 0; btn < KB_BTN_COUNT && y < SIM_PANEL_H - 8; btn++) {
        char keys[40] = "";
        if (p->rebinding && btn < p->rebind_step) snprintf(keys, sizeof keys, "%s", p->pending[btn].key);
        else
            for (int i = 0; i < n; i++)
                if (e[i].button == btn) {
                    size_t l = strlen(keys);
                    snprintf(keys + l, sizeof keys - l, "%s%s", l ? "," : "", e[i].key);
                }
        char line[48];
        snprintf(line, sizeof line, "%-6s %.18s", kb_button_name((kb_button)btn), keys);
        kb_text(line, 5, y, (p->rebinding && btn == p->rebind_step) ? ACC : FG);
        y += 9;
    }
}

static void page_log(void) {
    int n = kb_log_count();
    int lines = (SIM_PANEL_H - 16) / 9;
    int start = n > lines ? n - lines : 0;
    int y = 15;
    for (int i = start; i < n; i++) {
        const char *l = kb_log_line(i);
        char b[27];
        snprintf(b, sizeof b, "%s", l);
        kb_color c = !strncmp(l, "[error]", 7) ? ACC : !strncmp(l, "[warn]", 6) ? MID : FG;
        kb_text(b, 3, y, c);
        y += 9;
    }
    if (!n) kb_text("(empty)", 5, 15, MID);
}

static void page_help(void) {
    static const char *const lines[] = {
        "F1  CONSOLE HUD", "F2  THIS PANEL", "F3  NEXT PAGE", "F4  REBIND KEYS", "F5  RESET",
        "F6  SCALE MODE", "F7  SCANLINES/CRT", "F8  ROTATE", "F9  PAUSE", "F10 POWER",
        "F11 FULLSCREEN", "F12 SCREENSHOT", "CMD/CTRL+M MUTE", "CMD/CTRL+I SD CARD", "DROP FOLDER: SD CARD",
        "", "ARROWS DPAD  Z A  X B", "C C  A L  S R", "RETURN START", "RSHIFT SELECT",
    };
    int y = 15;
    for (size_t i = 0; i < sizeof lines / sizeof lines[0]; i++, y += 9)
        kb_text(lines[i], 5, y, i < 15 ? FG : MID);
}

void sim_panel_render(sim_panel *p, kb_hal *hal, const kb_present_opts *opts) {
    if (!p->surf) return;
    static const char *const titles[SIM_PAGE_COUNT] = { "\x7f DEBUG", "\x7f CONTROLLER", "\x7f LOG", "\x7f HELP" };
    kb_present_opts def;
    memset(&def, 0, sizeof def);
    kb_draw_state_push();
    kb_draw_state_reset();
    kb_target(p->surf);
    kb_cls(BG);
    int page = p->page % SIM_PAGE_COUNT;
    header(titles[page], page);
    switch (page) {
    case SIM_PAGE_STATS: g_panel = p; page_stats(opts ? opts : &def); break;
    case SIM_PAGE_INPUT: page_input(p, hal); break;
    case SIM_PAGE_LOG:   page_log(); break;
    default:             page_help(); break;
    }
    if (!kb_get_stats()->powered) { kb_rectfill(4, SIM_PANEL_H - 24, 152, 11, ACC); kb_text_centered("POWER OFF (F10)", 80, SIM_PANEL_H - 22, BG); }
    if (p->status_frames > 0) { kb_rectfill(4, SIM_PANEL_H - 12, 152, 11, MID); kb_text_centered(p->status, 80, SIM_PANEL_H - 10, FG); }
    kb_draw_state_pop();
    kb_resolve_argb_ex(p->surf, sim_panel_palette(), NULL, BG, p->argb);
}

static void frame_hook(void *user, kb_hal *hal, const uint32_t *argb, kb_present_opts *opts) {
    (void)argb;
    sim_panel *p = (sim_panel *)user;
    opts->panel_visible = p->visible;
    if (!p->visible) return;
    sim_panel_render(p, hal, opts);
    opts->panel = p->argb;
    opts->panel_w = SIM_PANEL_W;
    opts->panel_h = SIM_PANEL_H;
}

kb_host_hooks sim_panel_hooks(sim_panel *p) {
    kb_host_hooks h = { p, host_hook, frame_hook };
    return h;
}

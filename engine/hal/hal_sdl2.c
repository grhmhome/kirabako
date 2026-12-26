/* Kirabako — SDL2 HAL backend (macOS simulator; Linux/Raspberry Pi via KMSDRM or X11/Wayland).
 *
 * Receives the already-resolved 240×240 frame (≤5 colours) and scales it with nearest-neighbour.
 * Scanlines / CRT are host-side presentation effects applied after validation; they never touch the
 * console framebuffer. An optional side panel (the simulator debugger) is drawn to the right.
 *
 * Testing aid: if $KIRABAKO_WINDOW_DUMP is set, the final window contents are saved there as PNG on
 * shutdown (works with SDL_VIDEODRIVER=offscreen/dummy). */
#include "kirabako/kb_audio.h"
#include "kirabako/kb_core.h"
#include "kirabako/kb_debug.h"
#include "kirabako/kb_hal.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_BINDINGS 64
#define CRT_K 3   /* CRT texture = 3× console */

typedef struct sdl_impl {
    SDL_Window   *win;
    SDL_Renderer *ren;
    SDL_Texture  *tex;          /* 240×240 console */
    SDL_Texture  *crt_tex;      /* 720×720 CRT-processed console */
    SDL_Texture  *panel_tex;
    int           panel_tw, panel_th;
    uint32_t     *crt_buf;
    uint8_t       vignette[KB_SCREEN_W * KB_SCREEN_H];
    SDL_GameController *pads[4];
    struct { SDL_Scancode sc; int button; } binds[MAX_BINDINGS];
    int  nbinds;
    bool fullscreen;
    bool panel_was_visible;
    bool fixed_size;            /* --display WxH: never resize the simulated display */
    int  disp_w, disp_h;        /* the display being simulated, in its own pixels (default: the console's 240×240) */
    SDL_Texture *disp_tex;      /* --display: the simulated screen, drawn at its own resolution, then magnified */
    SDL_AudioDeviceID audio;
    uint32_t *dump;
    int       dump_w, dump_h;
    uint32_t last[KB_SCREEN_W * KB_SCREEN_H];   /* the picture shown last, for while_resizing */
    kb_present_opts last_opts;
    bool have_last, presenting;
} sdl_impl;

static sdl_impl g_sdl;

static SDL_Scancode key_from_name(const char *name) {
    if (SDL_strcasecmp(name, "Enter") == 0) name = "Return";
    if (SDL_strcasecmp(name, "RShift") == 0) name = "Right Shift";
    if (SDL_strcasecmp(name, "LShift") == 0) name = "Left Shift";
    return SDL_GetScancodeFromName(name);
}

static bool sdl_set_bindings(kb_hal *h, const kb_keymap_entry *e, int n) {
    sdl_impl *s = (sdl_impl *)h->impl;
    if (!e || n <= 0) return false;
    int k = 0;
    for (int i = 0; i < n && k < MAX_BINDINGS; i++) {
        SDL_Scancode sc = key_from_name(e[i].key);
        if (sc == SDL_SCANCODE_UNKNOWN || e[i].button < 0 || e[i].button >= KB_BTN_COUNT) {
            kb_log(KB_LOG_WARN, "ignoring binding %d='%s'", e[i].button, e[i].key);
            continue;
        }
        s->binds[k].sc = sc;
        s->binds[k].button = e[i].button;
        k++;
    }
    if (!k) return false;
    s->nbinds = k;
    return true;
}

static int sdl_get_bindings(kb_hal *h, kb_keymap_entry *out, int max) {
    sdl_impl *s = (sdl_impl *)h->impl;
    int n = 0;
    for (int i = 0; i < s->nbinds && n < max; i++, n++) {
        out[n].button = s->binds[i].button;
        snprintf(out[n].key, sizeof out[n].key, "%s", SDL_GetScancodeName(s->binds[i].sc));
    }
    return n;
}

static void load_bindings(kb_hal *h, const char *path) {
    kb_keymap_entry e[MAX_BINDINGS];
    int n = kb_keymap_defaults(e, MAX_BINDINGS);
    sdl_set_bindings(h, e, n);
    if (!path) return;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    char buf[8192];
    size_t len = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    char err[128] = "";
    kb_keymap_entry user[MAX_BINDINGS];
    int un = kb_keymap_parse(buf, len, user, MAX_BINDINGS, err, sizeof err);
    if (un > 0 && sdl_set_bindings(h, user, un)) kb_log(KB_LOG_INFO, "loaded %d key bindings from %s", un, path);
    else if (un < 0) kb_log(KB_LOG_WARN, "%s: %s (using defaults)", path, err);
}

static void open_pad(sdl_impl *s, int index) {
    if (!SDL_IsGameController(index)) return;
    for (int i = 0; i < 4; i++)
        if (!s->pads[i]) {
            s->pads[i] = SDL_GameControllerOpen(index);
            if (s->pads[i]) kb_log(KB_LOG_INFO, "controller connected: %s", SDL_GameControllerName(s->pads[i]));
            return;
        }
}

/* Windows and macOS hold the program up while a window is being dragged larger: the last picture is drawn again at every
 * new size, so it grows with the window */
static void sdl_present(kb_hal *h, const uint32_t *argb, const kb_present_opts *o);
static int SDLCALL while_resizing(void *ud, SDL_Event *e) {
    kb_hal *h = (kb_hal *)ud;
    sdl_impl *s = (sdl_impl *)h->impl;
    if (e->type == SDL_WINDOWEVENT && e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED && s->have_last && !s->presenting &&
        s->win && e->window.windowID == SDL_GetWindowID(s->win))
        sdl_present(h, s->last, &s->last_opts);
    return 0;
}

static bool sdl_init(kb_hal *h, const kb_hal_config *cfg) {
    sdl_impl *s = (sdl_impl *)h->impl;
    memset(s, 0, sizeof *s);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
#ifdef _WIN32
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");   /* sharp on 125%, 150%, ... screens, the window as large as others */
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS) != 0) {
        kb_log(KB_LOG_ERROR, "SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    int scale = cfg && cfg->window_scale > 0 ? cfg->window_scale : 3;
    int pw = cfg ? cfg->panel_width : 0;
    Uint32 flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    /* No desktop (Raspberry Pi console boot): KMSDRM/framebuffer drivers always run fullscreen at
     * the display's own resolution; the picture is letterboxed inside it. */
    const char *drv = SDL_GetCurrentVideoDriver();
    bool console_drv = drv && (!SDL_strcasecmp(drv, "KMSDRM") || !SDL_strcasecmp(drv, "RPI") || !SDL_strcasecmp(drv, "vivante"));
    if ((cfg && cfg->fullscreen) || console_drv) { flags |= SDL_WINDOW_FULLSCREEN_DESKTOP; s->fullscreen = true; }
    SDL_DisplayMode dm;
    if (SDL_GetDesktopDisplayMode(0, &dm) == 0) kb_log(KB_LOG_INFO, "desktop display %dx%d @%dHz (%s)", dm.w, dm.h, dm.refresh_rate, drv ? drv : "?");
    int ww, wh;
    if (cfg && cfg->window_w > 0 && cfg->window_h > 0) {   /* simulate another display: one window point per display pixel */
        ww = cfg->window_w; wh = cfg->window_h;
        SDL_Rect ub;
        if (SDL_GetDisplayUsableBounds(0, &ub) == 0 && ub.w > 0 && ub.h > 0)
            while (ww > ub.w || wh > ub.h) { ww /= 2; wh /= 2; }   /* too big for the desktop: show it at ½, ¼ ... */
    }
    else {
        /* keep the first window on screen: shrink the scale until it fits the usable desktop */
        SDL_Rect ub;
        if (SDL_GetDisplayUsableBounds(0, &ub) == 0 && ub.w > 0 && ub.h > 0)
            while (scale > 1 && ((KB_SCREEN_W + pw) * scale > ub.w || KB_SCREEN_H * scale > ub.h)) scale--;
        ww = (KB_SCREEN_W + pw) * scale; wh = KB_SCREEN_H * scale;
    }
    s->win = SDL_CreateWindow(cfg && cfg->title ? cfg->title : "Kirabako",
                              SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh, flags);
    s->panel_was_visible = cfg && cfg->panel_width > 0;
    s->fixed_size = cfg && cfg->window_w > 0 && cfg->window_h > 0;
    s->disp_w = s->fixed_size ? cfg->window_w : KB_SCREEN_W;
    s->disp_h = s->fixed_size ? cfg->window_h : KB_SCREEN_H;
    if (!s->win) { kb_log(KB_LOG_ERROR, "SDL_CreateWindow: %s", SDL_GetError()); SDL_Quit(); return false; }
    SDL_SetWindowMinimumSize(s->win, KB_SCREEN_W, KB_SCREEN_H);
    Uint32 rflags = SDL_RENDERER_ACCELERATED | ((cfg && cfg->vsync) ? SDL_RENDERER_PRESENTVSYNC : 0);
    s->ren = SDL_CreateRenderer(s->win, -1, rflags);
    if (!s->ren) s->ren = SDL_CreateRenderer(s->win, -1, SDL_RENDERER_SOFTWARE);
    if (!s->ren) { kb_log(KB_LOG_ERROR, "SDL_CreateRenderer: %s", SDL_GetError()); SDL_DestroyWindow(s->win); SDL_Quit(); return false; }
    s->tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, KB_SCREEN_W, KB_SCREEN_H);
    if (!s->tex) { kb_log(KB_LOG_ERROR, "SDL_CreateTexture: %s", SDL_GetError()); return false; }
    SDL_SetTextureScaleMode(s->tex, SDL_ScaleModeNearest);
    /* CRT vignette table: 1.0 in the centre falling to ~0.72 in the corners (stored ×255). */
    for (int y = 0; y < KB_SCREEN_H; y++)
        for (int x = 0; x < KB_SCREEN_W; x++) {
            float dx = (x + 0.5f) / KB_SCREEN_W - 0.5f, dy = (y + 0.5f) / KB_SCREEN_H - 0.5f;
            float v = 1.0f - 0.56f * (dx * dx + dy * dy) * 2.0f;
            s->vignette[y * KB_SCREEN_W + x] = (uint8_t)(v * 255.0f);
        }
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(s->ren, &info) == 0)
        kb_log(KB_LOG_INFO, "SDL %s video, renderer '%s'", SDL_GetCurrentVideoDriver(), info.name);
    load_bindings(h, cfg ? cfg->input_config_path : NULL);
    SDL_AddEventWatch(while_resizing, h);
    for (int i = 0; i < SDL_NumJoysticks(); i++) open_pad(s, i);
    return true;
}

static void write_dump(sdl_impl *s) {
    const char *path = getenv("KIRABAKO_WINDOW_DUMP");
    if (!path || !s->dump) return;
    if (kb_png_write(path, s->dump, s->dump_w, s->dump_h) == 0) kb_log(KB_LOG_INFO, "window dump: %s (%dx%d)", path, s->dump_w, s->dump_h);
}

static void sdl_shutdown(kb_hal *h) {
    sdl_impl *s = (sdl_impl *)h->impl;
    SDL_DelEventWatch(while_resizing, h);
    write_dump(s);
    free(s->dump);
    free(s->crt_buf);
    for (int i = 0; i < 4; i++) if (s->pads[i]) SDL_GameControllerClose(s->pads[i]);
    if (s->panel_tex) SDL_DestroyTexture(s->panel_tex);
    if (s->disp_tex) SDL_DestroyTexture(s->disp_tex);
    s->disp_tex = NULL;
    if (s->crt_tex) SDL_DestroyTexture(s->crt_tex);
    if (s->tex) SDL_DestroyTexture(s->tex);
    if (s->ren) SDL_DestroyRenderer(s->ren);
    if (s->win) SDL_DestroyWindow(s->win);
    SDL_Quit();
    memset(s, 0, sizeof *s);
}

/* ------------------------------------------------------------------ audio */
static void SDLCALL audio_cb(void *ud, Uint8 *stream, int len) {
    (void)ud;
    kb_audio_mix((int16_t *)(void *)stream, len / 4);   /* SDL holds the device lock here */
}
static void audio_lock(void *ud) { SDL_LockAudioDevice((SDL_AudioDeviceID)(uintptr_t)ud); }
static void audio_unlock(void *ud) { SDL_UnlockAudioDevice((SDL_AudioDeviceID)(uintptr_t)ud); }

static bool sdl_audio_open(kb_hal *h) {
    sdl_impl *s = (sdl_impl *)h->impl;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { kb_log(KB_LOG_WARN, "SDL audio init: %s", SDL_GetError()); return false; }
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = KB_AUDIO_RATE; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 512;
    want.callback = audio_cb;
    s->audio = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);   /* no changes allowed: SDL converts */
    if (!s->audio) { kb_log(KB_LOG_WARN, "SDL_OpenAudioDevice: %s", SDL_GetError()); return false; }
    kb_audio_set_lock(audio_lock, audio_unlock, (void *)(uintptr_t)s->audio);
    SDL_PauseAudioDevice(s->audio, 0);
    kb_log(KB_LOG_INFO, "audio: %s, %d Hz, %d-sample buffer", SDL_GetCurrentAudioDriver(), have.freq, have.samples);
    return true;
}

static void sdl_audio_close(kb_hal *h) {
    sdl_impl *s = (sdl_impl *)h->impl;
    if (!s->audio) return;
    SDL_CloseAudioDevice(s->audio);
    kb_audio_set_lock(NULL, NULL, NULL);
    s->audio = 0;
}

/* ------------------------------------------------------------------ input */
static kb_buttons pad_buttons(SDL_GameController *p) {
    kb_buttons b = 0;
    if (!p) return 0;
#define PB(sdlb, kwb) if (SDL_GameControllerGetButton(p, sdlb)) b |= KB_BTN_MASK(kwb)
    PB(SDL_CONTROLLER_BUTTON_DPAD_UP, KB_BTN_UP);       PB(SDL_CONTROLLER_BUTTON_DPAD_DOWN, KB_BTN_DOWN);
    PB(SDL_CONTROLLER_BUTTON_DPAD_LEFT, KB_BTN_LEFT);   PB(SDL_CONTROLLER_BUTTON_DPAD_RIGHT, KB_BTN_RIGHT);
    PB(SDL_CONTROLLER_BUTTON_A, KB_BTN_A);              PB(SDL_CONTROLLER_BUTTON_B, KB_BTN_B);
    PB(SDL_CONTROLLER_BUTTON_X, KB_BTN_C);              PB(SDL_CONTROLLER_BUTTON_Y, KB_BTN_C);
    PB(SDL_CONTROLLER_BUTTON_LEFTSHOULDER, KB_BTN_L);   PB(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, KB_BTN_R);
    PB(SDL_CONTROLLER_BUTTON_START, KB_BTN_START);      PB(SDL_CONTROLLER_BUTTON_BACK, KB_BTN_SELECT);
#undef PB
    const int dz = 16000;
    int ax = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTX), ay = SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_LEFTY);
    if (ax < -dz) b |= KB_BTN_MASK(KB_BTN_LEFT);
    if (ax > dz)  b |= KB_BTN_MASK(KB_BTN_RIGHT);
    if (ay < -dz) b |= KB_BTN_MASK(KB_BTN_UP);
    if (ay > dz)  b |= KB_BTN_MASK(KB_BTN_DOWN);
    if (SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > 16000)  b |= KB_BTN_MASK(KB_BTN_L);
    if (SDL_GameControllerGetAxis(p, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 16000) b |= KB_BTN_MASK(KB_BTN_R);
    return b;
}

static void sdl_poll(kb_hal *h, kb_hal_input *out) {
    sdl_impl *s = (sdl_impl *)h->impl;
    out->host = 0;
    out->key_pressed[0] = '\0';
    out->dropped_path[0] = '\0';
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT: out->host |= KB_HOST_QUIT; break;
        case SDL_DROPFILE:
            if (e.drop.file) {
                snprintf(out->dropped_path, sizeof out->dropped_path, "%s", e.drop.file);
                out->host |= KB_HOST_DROP;
                SDL_free(e.drop.file);
            }
            break;
        case SDL_CONTROLLERDEVICEADDED: open_pad(s, e.cdevice.which); break;
        case SDL_CONTROLLERDEVICEREMOVED:
            for (int i = 0; i < 4; i++)
                if (s->pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s->pads[i])) == e.cdevice.which) {
                    SDL_GameControllerClose(s->pads[i]); s->pads[i] = NULL;
                    kb_log(KB_LOG_INFO, "controller disconnected");
                }
            break;
        case SDL_KEYDOWN: {
            if (e.key.repeat) break;
            SDL_Scancode sc = e.key.keysym.scancode;
            SDL_Keymod mod = SDL_GetModState();
            bool cmd = (mod & (KMOD_CTRL | KMOD_GUI)) != 0;
            uint32_t hk = 0;
            switch (sc) {
            case SDL_SCANCODE_F1:  hk = KB_HOST_TOGGLE_HUD; break;
            case SDL_SCANCODE_F2:  hk = KB_HOST_TOGGLE_PANEL; break;
            case SDL_SCANCODE_F3:  hk = KB_HOST_PANEL_PAGE; break;
            case SDL_SCANCODE_F4:  hk = KB_HOST_REBIND; break;
            case SDL_SCANCODE_F5:  hk = KB_HOST_RESET; break;
            case SDL_SCANCODE_F6:  hk = KB_HOST_CYCLE_SCALE; break;
            case SDL_SCANCODE_F7:  hk = KB_HOST_CYCLE_EFFECT; break;
            case SDL_SCANCODE_F8:  hk = KB_HOST_ROTATE; break;
            case SDL_SCANCODE_F9:  hk = KB_HOST_PAUSE; break;
            case SDL_SCANCODE_F10: hk = KB_HOST_POWER; break;
            case SDL_SCANCODE_F11: hk = KB_HOST_FULLSCREEN; break;
            case SDL_SCANCODE_F12: hk = KB_HOST_SCREENSHOT; break;
            case SDL_SCANCODE_RETURN: if (mod & (KMOD_ALT | KMOD_GUI)) hk = KB_HOST_FULLSCREEN; break;
            case SDL_SCANCODE_M: if (cmd) hk = KB_HOST_MUTE; break;
            case SDL_SCANCODE_I: if (cmd) hk = KB_HOST_CARD; break;
            default: break;
            }
            out->host |= hk;
            if (!hk && !cmd && !out->key_pressed[0])
                snprintf(out->key_pressed, sizeof out->key_pressed, "%s", SDL_GetScancodeName(sc));
            break;
        }
        default: break;
        }
    }
    const Uint8 *ks = SDL_GetKeyboardState(NULL);
    kb_buttons b = 0;
    bool modifier_combo = (SDL_GetModState() & (KMOD_ALT | KMOD_GUI | KMOD_CTRL)) != 0;
    for (int i = 0; i < s->nbinds; i++)
        if (ks[s->binds[i].sc] && !modifier_combo)
            b |= KB_BTN_MASK(s->binds[i].button);
    for (int i = 0; i < 4; i++) b |= pad_buttons(s->pads[i]);
    out->buttons = b;
}

/* ---------------------------------------------------------------- present */
static void crt_process(sdl_impl *s, const uint32_t *argb) {
    const int W = KB_SCREEN_W * CRT_K;
    /* aperture-grille mask per sub-column (R, G, B emphasis) and scanline per sub-row, ×256 */
    static const int mask[3][3] = { { 256, 180, 180 }, { 180, 256, 180 }, { 180, 180, 256 } };
    static const int row_gain[3] = { 300, 300, 150 };
    for (int y = 0; y < KB_SCREEN_H; y++)
        for (int x = 0; x < KB_SCREEN_W; x++) {
            uint32_t p = argb[y * KB_SCREEN_W + x];
            int r = (p >> 16) & 255, g = (p >> 8) & 255, b = p & 255;
            int vg = s->vignette[y * KB_SCREEN_W + x];
            for (int sy = 0; sy < CRT_K; sy++) {
                uint32_t *row = s->crt_buf + (size_t)(y * CRT_K + sy) * W + (size_t)x * CRT_K;
                for (int sx = 0; sx < CRT_K; sx++) {
                    int gain = row_gain[sy] * vg / 255;
                    int rr = r * mask[sx][0] / 256 * gain / 256, gg = g * mask[sx][1] / 256 * gain / 256, bb = b * mask[sx][2] / 256 * gain / 256;
                    if (rr > 255) rr = 255;
                    if (gg > 255) gg = 255;
                    if (bb > 255) bb = 255;
                    row[sx] = 0xFF000000u | ((uint32_t)rr << 16) | ((uint32_t)gg << 8) | (uint32_t)bb;
                }
            }
        }
}

/* The console picture into rectangle d of the current render target (texture upload, CRT, scanlines). */
static void draw_console(sdl_impl *s, const uint32_t *argb, const kb_present_opts *o, const SDL_Rect *dr) {
    SDL_Rect d = *dr;
    if (!argb) return;
    {
        SDL_Texture *src = s->tex;
        if (o->effect == KB_EFFECT_CRT) {
            if (!s->crt_tex) {
                s->crt_tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                               KB_SCREEN_W * CRT_K, KB_SCREEN_H * CRT_K);
                s->crt_buf = (uint32_t *)malloc(sizeof(uint32_t) * KB_SCREEN_W * CRT_K * KB_SCREEN_H * CRT_K);
                if (s->crt_tex) SDL_SetTextureScaleMode(s->crt_tex, SDL_ScaleModeLinear);
            }
            if (s->crt_tex && s->crt_buf) {
                crt_process(s, argb);
                SDL_UpdateTexture(s->crt_tex, NULL, s->crt_buf, KB_SCREEN_W * CRT_K * 4);
                src = s->crt_tex;
            }
        }
        if (src == s->tex) SDL_UpdateTexture(s->tex, NULL, argb, KB_SCREEN_W * 4);
        SDL_RenderCopyEx(s->ren, src, NULL, &d, 90.0 * (int)o->orientation, NULL, SDL_FLIP_NONE);
        if (o->effect == KB_EFFECT_SCANLINES) {
            float step = (float)d.h / (float)KB_SCREEN_H;
            if (step >= 2.0f) {
                SDL_SetRenderDrawBlendMode(s->ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(s->ren, 0, 0, 0, 96);
                int thick = step >= 4.0f ? (int)(step / 3.0f) : 1;
                for (int r = 0; r < KB_SCREEN_H; r++) {
                    int off = (int)((r + 1) * step) - thick;
                    SDL_Rect line = (o->orientation & 1) ? (SDL_Rect){ d.x + (int)((r + 1) * (float)d.w / KB_SCREEN_W) - thick, d.y, thick, d.h }
                                                         : (SDL_Rect){ d.x, d.y + off, d.w, thick };
                    SDL_RenderFillRect(s->ren, &line);
                }
                SDL_SetRenderDrawBlendMode(s->ren, SDL_BLENDMODE_NONE);
            }
        }
    }
}

/* --display WxH: draw the simulated screen at its own resolution (borders, layout and scaling exactly as
 * that device would show them), then magnify the whole screen into the window by a whole number when it
 * fits (so a 720×720 display looks like a 720×720 panel), with the debugger panel beside it. */
static bool present_simulated(sdl_impl *s, const uint32_t *argb, const kb_present_opts *o, bool panel, int ow, int oh) {
    int W = s->disp_w, H = s->disp_h;
    if (!s->disp_tex) {
        s->disp_tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W, H);
        if (!s->disp_tex) { kb_log(KB_LOG_WARN, "no render target (%s): drawing --display directly", SDL_GetError()); s->fixed_size = false; return false; }
        SDL_SetTextureScaleMode(s->disp_tex, SDL_ScaleModeNearest);
    }
    kb_layout L;
    if (!kb_layout_compute(W, H, o->scale_mode, 0, 0, &L)) return false;
    SDL_SetRenderTarget(s->ren, s->disp_tex);
    SDL_SetRenderDrawColor(s->ren, 0, 0, 0, 255);
    SDL_RenderClear(s->ren);
    SDL_Rect d = { L.x, L.y, L.size, L.size };
    draw_console(s, argb, o, &d);
    SDL_SetRenderTarget(s->ren, NULL);
    /* window: the simulated screen, then the panel at a whole-number scale on its right */
    int pk = 0, pw = 0, ph = 0;
    if (panel) { pk = oh / (o->panel_h > 0 ? o->panel_h : KB_SCREEN_H); if (pk < 1) pk = 1; pw = o->panel_w * pk; ph = o->panel_h * pk; }
    int area = ow - pw > 16 ? ow - pw : ow;
    double z = (double)area / W < (double)oh / H ? (double)area / W : (double)oh / H;
    if (z >= 1.0) z = (double)(int)z;
    int dw = (int)(W * z), dh = (int)(H * z);
    SDL_Rect win = { (area - dw) / 2, (oh - dh) / 2, dw, dh };
    SDL_RenderCopy(s->ren, s->disp_tex, NULL, &win);
    if (panel && s->panel_tex) {
        SDL_Rect pr = { win.x + win.w, (oh - ph) / 2, pw, ph };
        SDL_RenderCopy(s->ren, s->panel_tex, NULL, &pr);
    }
    return true;
}

static void sdl_present(kb_hal *h, const uint32_t *argb, const kb_present_opts *o) {
    sdl_impl *s = (sdl_impl *)h->impl;
    kb_present_opts def;
    memset(&def, 0, sizeof def);
    if (!o) o = &def;
    s->presenting = true;
    if (argb && argb != s->last) {
        memcpy(s->last, argb, sizeof s->last);
        s->last_opts = *o;
        s->have_last = true;
    }
    if (o->fullscreen != s->fullscreen) {
        SDL_SetWindowFullscreen(s->win, o->fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        s->fullscreen = o->fullscreen;
    }
    bool panel = o->panel_visible && o->panel && o->panel_w > 0 && o->panel_h > 0;
    if (panel != s->panel_was_visible && !s->fullscreen && !s->fixed_size) {
        /* grow / shrink the window so the console keeps its size */
        int ww, wh;
        SDL_GetWindowSize(s->win, &ww, &wh);
        int k = wh / KB_SCREEN_H;
        if (k < 1) k = 1;
        int pw = panel ? o->panel_w : 0;
        SDL_SetWindowSize(s->win, (KB_SCREEN_W + pw) * k, KB_SCREEN_H * k);
    }
    s->panel_was_visible = panel;

    SDL_SetRenderDrawColor(s->ren, 0, 0, 0, 255);
    SDL_RenderClear(s->ren);
    int ow, oh;
    SDL_GetRendererOutputSize(s->ren, &ow, &oh);

    /* layout: one shared, unit-tested function — square picture, centred, black borders */
    kb_layout L;
    if (!kb_layout_compute(ow, oh, o->scale_mode, panel ? o->panel_w : 0, panel ? o->panel_h : 0, &L)) { SDL_RenderPresent(s->ren); s->presenting = false; return; }
    SDL_Rect d = { L.x, L.y, L.size, L.size };

    if (panel) {
        if (!s->panel_tex || s->panel_tw != o->panel_w || s->panel_th != o->panel_h) {
            if (s->panel_tex) SDL_DestroyTexture(s->panel_tex);
            s->panel_tex = SDL_CreateTexture(s->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, o->panel_w, o->panel_h);
            if (s->panel_tex) SDL_SetTextureScaleMode(s->panel_tex, SDL_ScaleModeNearest);
            s->panel_tw = o->panel_w; s->panel_th = o->panel_h;
        }
        if (s->panel_tex) SDL_UpdateTexture(s->panel_tex, NULL, o->panel, o->panel_w * 4);
    }
    if (s->fixed_size && present_simulated(s, argb, o, panel, ow, oh)) goto done;
    draw_console(s, argb, o, &d);
    if (panel && s->panel_tex) {
        SDL_Rect pr = { L.panel_x, L.panel_y, L.panel_w, L.panel_h };
        SDL_RenderCopy(s->ren, s->panel_tex, NULL, &pr);
    }
done:
    if (getenv("KIRABAKO_WINDOW_DUMP") && ow > 0 && oh > 0 && ow <= 8192 && oh <= 8192) {
        if (s->dump_w != ow || s->dump_h != oh) {
            free(s->dump);
            s->dump = (uint32_t *)malloc(sizeof(uint32_t) * (size_t)ow * (size_t)oh);
            s->dump_w = ow; s->dump_h = oh;
        }
        if (s->dump) SDL_RenderReadPixels(s->ren, NULL, SDL_PIXELFORMAT_ARGB8888, s->dump, ow * 4);
    }
    SDL_RenderPresent(s->ren);
    s->presenting = false;
}

static uint64_t sdl_ticks(kb_hal *h) {
    (void)h;
    static uint64_t freq;
    if (!freq) freq = SDL_GetPerformanceFrequency();
    uint64_t c = SDL_GetPerformanceCounter();
    return (c / freq) * 1000000u + ((c % freq) * 1000000u) / freq;
}

static void sdl_sleep(kb_hal *h, uint64_t us) {
    (void)h;
    if (us >= 1000) SDL_Delay((Uint32)(us / 1000));
}

static void sdl_title(kb_hal *h, const char *t) {
    sdl_impl *s = (sdl_impl *)h->impl;
    if (s->win && t) SDL_SetWindowTitle(s->win, t);
}

/* The size of the display being simulated, not of the Mac window: by default the console's own
 * 240×240 screen (the window just magnifies it), or the W×H given with --display. Window pixels would
 * report e.g. 1440×1440 on a Retina Mac, which describes the host, not the console. */
static bool sdl_output_size(kb_hal *h, int *w, int *hh) {
    sdl_impl *s = (sdl_impl *)h->impl;
    if (!s->ren) return false;
    *w = s->disp_w > 0 ? s->disp_w : KB_SCREEN_W;
    *hh = s->disp_h > 0 ? s->disp_h : KB_SCREEN_H;
    return true;
}

static kb_hal g_hal_sdl2 = { "sdl2", sdl_init, sdl_shutdown, sdl_poll, sdl_present, sdl_ticks, sdl_sleep, sdl_title,
                             sdl_audio_open, sdl_audio_close, sdl_set_bindings, sdl_get_bindings, sdl_output_size, NULL, &g_sdl };

kb_hal *kb_hal_sdl2(void) { return &g_hal_sdl2; }

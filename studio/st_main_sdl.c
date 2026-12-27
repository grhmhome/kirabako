/* Kirabako Studio: the desktop window (SDL2). It only turns SDL events into Studio input and shows the canvas
 * the Studio draws; everything else is in st_app.c, which the tests drive without a window.
 *
 *   kirabako-studio [project.kbproj]
 *
 * New projects go to ~/Documents/Kirabako Projects (or ~/Kirabako Projects without a Documents folder). */
#define _POSIX_C_SOURCE 200809L
#include <SDL.h>
#include <signal.h>
#include <stdint.h>
#ifndef _WIN32
#include <spawn.h>
#endif
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "st_app.h"
#include "kirabako/kb_audio.h"
#include "kirabako/kb_platform.h"

#ifdef _WIN32
#define RUNNER "kirabako-run.exe"
#else
#define RUNNER "kirabako-run"
#endif

/* the folder this program is in, with a '/' at the end; SDL_free it */
static char *base_path(void) {
    char *b = SDL_GetBasePath();
#ifdef _WIN32
    kb_win_slashes(b);
#endif
    return b;
}

/* the speakers: the engine's mixer plays the Studio's sound previews */
static void SDLCALL audio_cb(void *ud, Uint8 *stream, int len) {
    (void)ud;
    kb_audio_mix((int16_t *)(void *)stream, len / 4);
}
static void audio_lock(void *ud) { SDL_LockAudioDevice((SDL_AudioDeviceID)(uintptr_t)ud); }
static void audio_unlock(void *ud) { SDL_UnlockAudioDevice((SDL_AudioDeviceID)(uintptr_t)ud); }

static SDL_AudioDeviceID open_audio(void) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { fprintf(stderr, "kirabako-studio: no sound (%s)\n", SDL_GetError()); return 0; }
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = KB_AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = audio_cb;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);   /* SDL converts to what the device wants */
    if (!dev) { fprintf(stderr, "kirabako-studio: no sound (%s)\n", SDL_GetError()); return 0; }
    kb_audio_set_lock(audio_lock, audio_unlock, (void *)(uintptr_t)dev);
    SDL_PauseAudioDevice(dev, 0);
    return dev;
}

static bool has_font(const char *dir) {
    char p[1200];
    snprintf(p, sizeof p, "%s/FiraSans-Regular.ttf", dir);
    struct stat st;
    return stat(p, &st) == 0;
}

/* the fonts: next to the program (or in the .app's Resources), in an installed share folder, or in the sources */
static bool find_fonts(char *out, size_t cap) {
    const char *env = getenv("KIRABAKO_STUDIO_FONTS");
    if (env && has_font(env)) { snprintf(out, cap, "%s", env); return true; }
    char *base = base_path();
    if (base) {
        const char *tries[] = { "fonts", "../share/kirabako-studio/fonts", "../Resources/fonts" };
        for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
            snprintf(out, cap, "%s%s", base, tries[i]);
            if (has_font(out)) { SDL_free(base); return true; }
        }
        SDL_free(base);
    }
#ifdef KB_SOURCE_DIR
    snprintf(out, cap, "%s/studio/assets/fonts", KB_SOURCE_DIR);
    if (has_font(out)) return true;
#endif
    return false;
}

static void projects_dir(char *out, size_t cap) {
#ifdef _WIN32
    char d[900];   /* wherever Windows keeps Documents (OneDrive often does) */
    if (kb_win_known_folder(KB_WIN_DOCUMENTS, d, sizeof d)) { snprintf(out, cap, "%s/Kirabako Projects", d); return; }
#endif
    const char *home = getenv("HOME");
    if (!home || !*home) { snprintf(out, cap, "Kirabako Projects"); return; }
    char docs[1100];
    snprintf(docs, sizeof docs, "%s/Documents", home);
    struct stat st;
    if (stat(docs, &st) == 0 && S_ISDIR(st.st_mode)) snprintf(out, cap, "%s/Kirabako Projects", docs);
    else snprintf(out, cap, "%s/Kirabako Projects", home);
}

#ifndef _WIN32
extern char **environ;
#endif

/* the player for Play: $KIRABAKO_RUN, next to this program, next to the .app, or in the build folder */
static bool find_runner(char *out, size_t cap) {
    const char *env = getenv("KIRABAKO_RUN");
    if (env && access(env, X_OK) == 0) { snprintf(out, cap, "%s", env); return true; }
    char *base = base_path();
    if (base) {
        const char *tries[] = { RUNNER, "../../../" RUNNER, "../MacOS/" RUNNER };
        for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
            snprintf(out, cap, "%s%s", base, tries[i]);
            if (access(out, X_OK) == 0) { SDL_free(base); return true; }
        }
        SDL_free(base);
    }
#ifdef KB_BINARY_DIR
    snprintf(out, cap, "%s/" RUNNER, KB_BINARY_DIR);
    if (access(out, X_OK) == 0) return true;
#endif
    return false;
}

/* the simulator: $KIRABAKO_SIM, next to this program, next to the .app, or in the build folder */
static bool find_sim(char *out, size_t cap) {
#if defined(_WIN32)
    static const char *const tries[] = { "Kirabako Simulator.exe", "kirabako-sim.exe" };
#elif defined(__APPLE__)
    static const char *const tries[] = { "../../../Kirabako Simulator.app/Contents/MacOS/Kirabako Simulator", "../../../kirabako-sim" };
#else
    static const char *const tries[] = { "kirabako-sim" };
#endif
    const char *env = getenv("KIRABAKO_SIM");
    if (env && access(env, X_OK) == 0) { snprintf(out, cap, "%s", env); return true; }
    char *base = base_path();
    if (base) {
        for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
            snprintf(out, cap, "%s%s", base, tries[i]);
            if (access(out, X_OK) == 0) { SDL_free(base); return true; }
        }
        SDL_free(base);
    }
#ifdef KB_BINARY_DIR
    snprintf(out, cap, "%s/kirabako-sim", KB_BINARY_DIR);
    if (access(out, X_OK) == 0) return true;
#endif
    out[0] = 0;
    return false;
}

/* Kirabako for the RG CubeXX, put in standalone CubeXX folders: $KIRABAKO_CUBEXX_OVERLAY, inside the .app, or in
 * the sources (platform/rg-cubexx/dist/overlay, made by build-overlay.sh) */
static bool find_overlay(char *out, size_t cap) {
    const char *env = getenv("KIRABAKO_CUBEXX_OVERLAY");
    if (env && access(env, R_OK) == 0) { snprintf(out, cap, "%s", env); return true; }
    char *base = base_path();
    if (base) {
        const char *tries[] = { "../Resources/rg-cubexx/overlay", "rg-cubexx/overlay" };
        for (size_t i = 0; i < sizeof tries / sizeof tries[0]; i++) {
            snprintf(out, cap, "%s%s", base, tries[i]);
            if (access(out, R_OK) == 0) { SDL_free(base); return true; }
        }
        SDL_free(base);
    }
#ifdef KB_SOURCE_DIR
    snprintf(out, cap, "%s/platform/rg-cubexx/dist/overlay", KB_SOURCE_DIR);
    if (access(out, R_OK) == 0) return true;
#endif
    out[0] = 0;
    return false;
}

/* starts another program and goes on; args end with NULL */
static bool start(const char *exe, const char *const *args, char *err, int errlen) {
#ifdef _WIN32
    bool ok = kb_win_start(exe, args);
#else
    char *argv[8] = { (char *)exe };
    for (int i = 0; args[i] && i < 6; i++) argv[i + 1] = (char *)args[i];
    pid_t pid;
    bool ok = posix_spawn(&pid, exe, NULL, NULL, argv, environ) == 0;
#endif
    if (!ok) snprintf(err, (size_t)errlen, "could not start %s", exe);
    return ok;
}

static bool run_sim(const char *cart, char *err, int errlen) {
    char sim[1200];
    if (!find_sim(sim, sizeof sim)) { snprintf(err, (size_t)errlen, "the simulator was not found next to the Studio"); return false; }
    const char *args[] = { "--card", cart, "--play", NULL };
    return start(sim, args, err, errlen);
}

static bool run_game(const char *cart, char *err, int errlen) {
    char runner[1200];
    if (!find_runner(runner, sizeof runner)) {
        snprintf(err, (size_t)errlen, "kirabako-run was not found (build it, or set KIRABAKO_RUN); the game is in %s", cart);
        return false;
    }
    const char *args[] = { cart, NULL };
    return start(runner, args, err, errlen);
}

/* shows a file in the Finder (macOS) or Explorer (Windows), or opens its folder (Linux) */
static void reveal(const char *path) {
#ifdef _WIN32
    kb_win_reveal(path);
#else
    pid_t pid;
#ifdef __APPLE__
    char *argv[] = { "open", "-R", (char *)path, NULL };
#else
    char dir[1200];
    snprintf(dir, sizeof dir, "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash && slash != dir) *slash = 0;
    char *argv[] = { "xdg-open", dir, NULL };
#endif
    posix_spawnp(&pid, argv[0], NULL, NULL, argv, environ);
#endif
}

static char *clip_get(void) {
    char *t = SDL_GetClipboardText();
    if (!t) return NULL;
    size_t n = strlen(t);
    char *c = malloc(n + 1);
    if (c) memcpy(c, t, n + 1);
#ifdef _WIN32
    /* Explorer's "Copy as path" gives "C:\Users\me\hero.png" with the quotes: pasted as C:/Users/me/hero.png */
    if (c && n > 5 && c[0] == '"' && c[2] == ':' && c[3] == '\\' && c[n - 1] == '"' && !strchr(c, '\n') && strchr(c + 1, '"') == c + n - 1) {
        memmove(c, c + 1, n - 2);
        c[n - 2] = 0;
        kb_win_slashes(c);
    }
#endif
    SDL_free(t);
    return c;
}
static const char *dropped(char *path) {
#ifdef _WIN32
    kb_win_slashes(path);
#endif
    return path;
}
static void clip_set(const char *text) { SDL_SetClipboardText(text); }

/* asks what to do with unsaved changes; true when it is fine to quit */
static bool confirm_quit(SDL_Window *win, st_app *app) {
    if (!app->dirty) return true;
    const SDL_MessageBoxButtonData buttons[] = {
        { SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel" },
        { 0, 1, "Don't save" },
        { SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 2, "Save" },
    };
    const SDL_MessageBoxData box = { SDL_MESSAGEBOX_WARNING, win, "Kirabako Studio",
                                     "This project has changes that are not saved.", 3, buttons, NULL };
    int choice = 0;
    if (SDL_ShowMessageBox(&box, &choice) != 0) return false;
    if (choice == 2) return st_app_save(app);
    return choice == 1;
}

/* what is on the screen */
static struct { SDL_Window *win; SDL_Renderer *ren; st_app *app; SDL_Texture *tex; int tw, th; bool busy; } V;

static void show(bool twice) {
    st_app *app = V.app;
    int dw, dh;
    if (V.busy || SDL_GetRendererOutputSize(V.ren, &dw, &dh) != 0 || dw < 1 || dh < 1) return;
    V.busy = true;
    /* microui acts on a click in the frame after it arrives; a second frame shows the result straight away */
    st_app_frame(app, dw, dh, (double)SDL_GetTicks64() / 1000.0);
    if (twice) st_app_frame(app, dw, dh, (double)SDL_GetTicks64() / 1000.0);
    if (!V.tex || V.tw != app->canvas.w || V.th != app->canvas.h) {
        if (V.tex) SDL_DestroyTexture(V.tex);
        V.tex = SDL_CreateTexture(V.ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, app->canvas.w, app->canvas.h);
        V.tw = app->canvas.w;
        V.th = app->canvas.h;
    }
    if (V.tex) {
        SDL_UpdateTexture(V.tex, NULL, app->canvas.px, app->canvas.w * 4);
        SDL_RenderClear(V.ren);
        SDL_RenderCopy(V.ren, V.tex, NULL, NULL);
        SDL_RenderPresent(V.ren);
    }
    V.busy = false;
}

/* Windows and macOS hold the program up while its window is dragged larger: the Studio is drawn again at every size */
static int SDLCALL while_resizing(void *ud, SDL_Event *e) {
    (void)ud;
    if (e->type == SDL_WINDOWEVENT && e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED && e->window.windowID == SDL_GetWindowID(V.win)) show(false);
    return 0;
}

/* why the Studio cannot start, where it can be read */
static void cannot(const char *text) {
    fprintf(stderr, "kirabako-studio: %s\n", text);
#ifdef _WIN32
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Kirabako Studio", text, NULL);
#endif
}

int main(int argc, char **argv) {
    kb_platform_args(&argc, &argv);
#ifdef _WIN32
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_WINDOWS_DPI_SCALING, "1");   /* sharp at 125%, 150%, ...: st_app gets the scale, as on a Retina Mac */
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
        cannot(SDL_GetError());
        return 1;
    }
    char fonts[1200], projects[1200];
    if (!find_fonts(fonts, sizeof fonts)) {
#ifdef _WIN32
        cannot("The fonts folder is missing. Unpack the whole Kirabako zip file, and keep this program in its folder.");
#else
        cannot("cannot find the Studio's fonts (set KIRABAKO_STUDIO_FONTS to studio/assets/fonts)");
#endif
        return 1;
    }
    projects_dir(projects, sizeof projects);
    /* no larger than the desktop, with room for the title bar: a small or a magnified screen may have fewer than 820 lines */
    int first_w = 1280, first_h = 820;
    SDL_Rect desk;
    if (SDL_GetDisplayUsableBounds(0, &desk) == 0 && desk.w > 0 && desk.h > 0) {
        if (first_w > desk.w - 16) first_w = desk.w - 16;
        if (first_h > desk.h - 48) first_h = desk.h - 48;
    }
    SDL_Window *win = SDL_CreateWindow("Kirabako Studio", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, first_w, first_h,
                                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!win) { cannot(SDL_GetError()); return 1; }
    SDL_SetWindowMinimumSize(win, 900, 600);
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) { cannot(SDL_GetError()); return 1; }

    int ww, wh, dw, dh;
    SDL_GetWindowSize(win, &ww, &wh);
    SDL_GetRendererOutputSize(ren, &dw, &dh);
    float scale = ww > 0 ? (float)dw / (float)ww : 1.0f;
    st_app *app = st_app_create(fonts, scale, projects);
    if (!app) { fprintf(stderr, "kirabako-studio: cannot load the fonts in %s\n", fonts); return 1; }
#ifndef _WIN32
    signal(SIGCHLD, SIG_IGN);   /* games started with Play are reaped by the system */
#endif
    app->run_game = run_game;
    char sim[1200];
    if (find_sim(sim, sizeof sim)) app->run_sim = run_sim;
    app->reveal = reveal;
    app->clip_get = clip_get;
    app->clip_set = clip_set;
    if (!find_runner(app->runner, sizeof app->runner)) app->runner[0] = 0;
    find_overlay(app->overlay, sizeof app->overlay);
    if (argc > 1) st_app_open(app, argv[1]);
    SDL_AudioDeviceID audio = open_audio();   /* the Studio works without sound too */

    V.ren = ren;
    V.win = win;
    V.app = app;
    SDL_AddEventWatch(while_resizing, NULL);
    char title[200] = "";
    bool running = true, redraw = true;
    SDL_StartTextInput();
    while (running) {
        SDL_Event e;
        int timeout = st_app_animating(app) ? 16 : (app->status[0] ? 250 : 1000);
        if (SDL_WaitEventTimeout(&e, timeout)) {
            do {
                redraw = true;
                st_ui *ui = app->ui;
                switch (e.type) {
                case SDL_QUIT:
                    if (confirm_quit(win, app)) running = false;
                    break;
                case SDL_WINDOWEVENT:
                    if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_DISPLAY_CHANGED) {
                        SDL_GetWindowSize(win, &ww, &wh);
                        SDL_GetRendererOutputSize(ren, &dw, &dh);
                        float ns = ww > 0 ? (float)dw / (float)ww : 1.0f;
                        if (ns != scale) {   /* moved to a screen with another pixel density: new sizes and fonts */
                            st_ui *nu = st_ui_create(fonts, ns);
                            if (nu) { st_ui_destroy(app->ui); app->ui = nu; scale = ns; }
                        }
                    }
                    break;
                case SDL_MOUSEMOTION: st_ui_mouse_move(ui, (int)(e.motion.x * scale), (int)(e.motion.y * scale)); break;
                case SDL_MOUSEBUTTONDOWN:
                case SDL_MOUSEBUTTONUP: {
                    int b = e.button.button == SDL_BUTTON_LEFT ? MU_MOUSE_LEFT : e.button.button == SDL_BUTTON_RIGHT ? MU_MOUSE_RIGHT
                                                                                                                       : MU_MOUSE_MIDDLE;
                    st_ui_mouse_button(ui, (int)(e.button.x * scale), (int)(e.button.y * scale), b, e.type == SDL_MOUSEBUTTONDOWN);
                    break;
                }
                case SDL_MOUSEWHEEL: st_ui_scroll(ui, (int)(-e.wheel.preciseY * 40.0f * scale)); break;
                case SDL_DROPFILE: st_app_drop(app, dropped(e.drop.file)); SDL_free(e.drop.file); break;
                case SDL_TEXTINPUT: if (!st_app_game_keys(app) && !app->song_focus) st_ui_text(ui, e.text.text); break;
                case SDL_KEYDOWN:
                case SDL_KEYUP: {
                    bool down = e.type == SDL_KEYDOWN;
                    SDL_Keymod mod = SDL_GetModState();
#ifdef __APPLE__
                    bool cmd = (mod & KMOD_GUI) != 0;
#else
                    bool cmd = (mod & KMOD_CTRL) != 0;
#endif
                    SDL_Keycode k = e.key.keysym.sym;
                    if (down && cmd && k >= 'a' && k <= 'z') { st_app_shortcut(app, (char)k, (mod & KMOD_SHIFT) != 0); break; }
                    /* Play in editor: while the game has the keyboard, keys play it (Esc gives them back) */
                    if (down && st_app_game_keys(app)) { if (k == SDLK_ESCAPE) app->play_focus = app->learn_focus = false; break; }
                    if (down && k == SDLK_ESCAPE && st_app_key(app, ST_KEY_ESCAPE)) break;   /* the code editor's list */
                    if (down && k == SDLK_ESCAPE) app->song_focus = false;
                    /* the code editor's keys (it takes Backspace and Return itself) */
                    int ck = k == SDLK_LEFT ? ST_KEY_LEFT : k == SDLK_RIGHT ? ST_KEY_RIGHT : k == SDLK_UP ? ST_KEY_UP
                           : k == SDLK_DOWN ? ST_KEY_DOWN : k == SDLK_HOME ? ST_KEY_HOME : k == SDLK_END ? ST_KEY_END
                           : k == SDLK_PAGEUP ? ST_KEY_PGUP : k == SDLK_PAGEDOWN ? ST_KEY_PGDN : k == SDLK_DELETE ? ST_KEY_DELETE
                           : k == SDLK_TAB ? ST_KEY_TAB : k == SDLK_BACKSPACE ? ST_KEY_BACKSPACE
                           : k == SDLK_RETURN || k == SDLK_KP_ENTER ? ST_KEY_RETURN : k == SDLK_SPACE ? ST_KEY_SPACE : 0;
                    if (down && ck && st_app_key(app, ck | ((mod & KMOD_SHIFT) ? ST_KEY_SHIFT : 0))) break;
#ifdef __APPLE__
                    bool word = (mod & KMOD_ALT) != 0;
#else
                    bool word = cmd;
#endif
                    if (down && ck && st_app_box_key(app, ck | ((mod & KMOD_SHIFT) ? ST_KEY_SHIFT : 0), word, cmd && !word)) break;   /* a text box's */
                    int mk = k == SDLK_BACKSPACE ? MU_KEY_BACKSPACE : k == SDLK_RETURN || k == SDLK_KP_ENTER ? MU_KEY_RETURN
                           : k == SDLK_LSHIFT || k == SDLK_RSHIFT ? MU_KEY_SHIFT : k == SDLK_LCTRL || k == SDLK_RCTRL ? MU_KEY_CTRL
                           : k == SDLK_LALT || k == SDLK_RALT ? MU_KEY_ALT : 0;
                    if (mk) st_ui_key(ui, mk, down);
                    break;
                }
                default: redraw = false; break;
                }
            } while (running && SDL_PollEvent(&e));
        }
        if (!running) break;
        {   /* the game's buttons, held now (Play in editor reads them while it has the keyboard) */
            static const SDL_Scancode keys[ST_GAME_KEY_COUNT] = { SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT,
                SDL_SCANCODE_RIGHT, SDL_SCANCODE_Z, SDL_SCANCODE_X, SDL_SCANCODE_C, SDL_SCANCODE_A, SDL_SCANCODE_S,
                SDL_SCANCODE_RETURN, SDL_SCANCODE_RSHIFT };
            const Uint8 *state = SDL_GetKeyboardState(NULL);
            bool held[ST_GAME_KEY_COUNT];
            for (int i = 0; i < ST_GAME_KEY_COUNT; i++) held[i] = state[keys[i]] != 0;
            app->play_keys = st_app_game_buttons(held);
            /* the music editor's piano: the bottom row from Z and the top row from Q, as on a tracker */
            static const SDL_Scancode piano[ST_PIANO_KEYS] = {
                SDL_SCANCODE_Z, SDL_SCANCODE_S, SDL_SCANCODE_X, SDL_SCANCODE_D, SDL_SCANCODE_C, SDL_SCANCODE_V, SDL_SCANCODE_G,
                SDL_SCANCODE_B, SDL_SCANCODE_H, SDL_SCANCODE_N, SDL_SCANCODE_J, SDL_SCANCODE_M, SDL_SCANCODE_COMMA,
                SDL_SCANCODE_2, SDL_SCANCODE_W, SDL_SCANCODE_3, SDL_SCANCODE_E, SDL_SCANCODE_R, SDL_SCANCODE_5, SDL_SCANCODE_T,
                SDL_SCANCODE_6, SDL_SCANCODE_Y, SDL_SCANCODE_7, SDL_SCANCODE_U, SDL_SCANCODE_I };
            unsigned pk = 0;
            for (int i = 0; i < ST_PIANO_KEYS; i++) if (state[piano[i]]) pk |= 1u << i;
            if (state[SDL_SCANCODE_Q]) pk |= 1u << 12;   /* Q is C too, an octave up from Z */
            if (SDL_GetModState() & (KMOD_GUI | KMOD_CTRL)) pk = 0;   /* Cmd+S and the rest are not notes */
            if (pk != app->piano_keys) redraw = true;
            app->piano_keys = pk;
        }
        if (!redraw && !st_app_animating(app) && !app->status[0]) continue;
        show(redraw);
        char t[200];
        if (app->has_project) snprintf(t, sizeof t, "%s%s — Kirabako Studio", app->proj.name, app->dirty ? " •" : "");
        else snprintf(t, sizeof t, "Kirabako Studio");
        if (strcmp(t, title)) { SDL_SetWindowTitle(win, t); snprintf(title, sizeof title, "%s", t); }
        redraw = false;
        if (app->status[0] && app->now >= app->status_until) app->status[0] = 0;
    }
    SDL_DelEventWatch(while_resizing, NULL);
    SDL_StopTextInput();
    st_app_destroy(app);
    if (audio) { SDL_CloseAudioDevice(audio); kb_audio_set_lock(NULL, NULL, NULL); }
    if (V.tex) SDL_DestroyTexture(V.tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}

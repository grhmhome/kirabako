/* kirabako-run — play one cartridge directly, without the OS (for developing cartridges).
 *   kirabako-run path/to/MyGame            (folder)
 *   kirabako-run MyGame.kbx                (archive)
 *   kirabako-run                           (a game bundled beside it: see find_bundled)
 * Holding START+SELECT for a second, closing the window, or kb.quit() ends it. */
#define _DEFAULT_SOURCE
#include "kirabako/kirabako.h"
#include "kirabako/kb_platform.h"
#include "kb_runtime.h"
#include "tool_util.h"

#include <dirent.h>
#include <time.h>

static struct {
    kb_session *s;
    int hold;
    bool printed_error;
    bool started, failed;    /* has it ever started; did the last session stop with an error */
    bool watch;              /* --watch: start again when a file of the cartridge changes */
    uint64_t seen, pending;  /* what its files looked like when it started, and at the last look */
    int look;
    char error[400];         /* why it could not be started again */
} R;

/* ---- looking at a game without a window: pictures every so many frames, the sound, the time a frame takes ---- */
#define SHEET_COLS 4
#define SHEET_MAX  40
static struct {
    kb_hal *hal;
    int every;
    const char *dir, *sheet;
    uint32_t *px;            /* the contact sheet, SHEET_COLS pictures wide with a 4-pixel gap */
    int n;
    double ms_sum, ms_max;
    uint64_t ms_n;
    int peak;
} CAP;

static void capture(uint64_t frame) {   /* the picture shown as frame `frame` (0 is the first) */
    const kb_stats *st = kb_get_stats();
    if (frame > 0) { CAP.ms_sum += st->frame_ms; CAP.ms_n++; if (st->frame_ms > CAP.ms_max) CAP.ms_max = st->frame_ms; }
    if (st->audio_peak > CAP.peak) CAP.peak = st->audio_peak;
    const uint32_t *f = CAP.every ? kb_hal_headless_last_frame(CAP.hal) : NULL;
    if (!f || (frame + 1) % (uint64_t)CAP.every) return;
    if (CAP.dir) {
        char p[PATH_MAX];
        if (snprintf(p, sizeof p, "%s/frame-%06llu.png", CAP.dir, (unsigned long long)frame + 1) < (int)sizeof p && kb_png_write(p, f, KB_SCREEN_W, KB_SCREEN_H) != 0)
            fprintf(stderr, "kirabako-run: could not write %s\n", p);
    }
    if (CAP.sheet && CAP.n < SHEET_MAX) {
        const int W = SHEET_COLS * (KB_SCREEN_W + 4), row = KB_SCREEN_H + 4;
        uint32_t *g = realloc(CAP.px, (size_t)W * (size_t)row * (size_t)(CAP.n / SHEET_COLS + 1) * sizeof *g);
        if (!g) return;
        CAP.px = g;
        int x0 = CAP.n % SHEET_COLS * (KB_SCREEN_W + 4), y0 = CAP.n / SHEET_COLS * row;
        if (x0 == 0) for (int i = 0; i < W * row; i++) g[y0 * W + i] = 0xFFFFFFFFu;
        for (int y = 0; y < KB_SCREEN_H; y++) memcpy(g + (y0 + y) * W + x0, f + y * KB_SCREEN_W, KB_SCREEN_W * sizeof *g);
        CAP.n++;
    }
}

/* raw sound to a WAV file: the header goes in front once the length is known */
static void wav_header(FILE *f, uint32_t bytes) {
    uint8_t h[44] = "RIFF....WAVEfmt \x10\0\0\0\1\0\2";
    const uint32_t rate = KB_AUDIO_RATE;
    const struct { int at; uint32_t v; } w[] = { { 4, bytes + 36 }, { 24, rate }, { 28, rate * 4 }, { 32, 4 | 16u << 16 }, { 40, bytes } };
    memcpy(h + 36, "data", 4);
    for (size_t i = 0; i < sizeof w / sizeof *w; i++) for (int k = 0; k < 4; k++) h[w[i].at + k] = (uint8_t)(w[i].v >> (8 * k));
    fwrite(h, 1, sizeof h, f);
}

static struct { kb_cart *cart; const char *path; kb_session_opts opts; char err[256]; bool quiet; } START;

/* ---- --watch: start again when a file of the cartridge changes ---- */
static uint64_t mix(uint64_t h, const void *data, size_t n) {   /* FNV-1a */
    const uint8_t *p = data;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211u;
    return h;
}
/* is this file where our own messages go (kirabako-run --watch . > log.txt)? it changes at every start */
static bool own_output(const struct stat *st) {
    struct stat o;
    for (int fd = 1; fd <= 2; fd++)
        if (st->st_ino && fstat(fd, &o) == 0 && o.st_ino == st->st_ino && o.st_dev == st->st_dev) return true;
    return false;
}
/* a number that changes when a file is added, removed, renamed or saved (names, sizes and times, not contents) */
static uint64_t look_at(const char *path, int depth) {
    struct stat st;
    if (stat(path, &st) != 0 || own_output(&st)) return 0;
    uint64_t h = mix(14695981039346656037u, path, strlen(path));
    if (!S_ISDIR(st.st_mode)) {
        int64_t v[4] = { (int64_t)st.st_size, (int64_t)st.st_mtime, (int64_t)st.st_ino, 0 };
#if defined(__APPLE__)
        v[3] = (int64_t)st.st_mtimespec.tv_nsec;
#elif defined(__linux__)
        v[3] = (int64_t)st.st_mtim.tv_nsec;
#endif
        return mix(h, v, sizeof v);
    }
    DIR *d = depth < 16 ? opendir(path) : NULL;
    if (!d) return h;
    for (struct dirent *e; (e = readdir(d));) {
        size_t n = strlen(e->d_name);
        /* hidden files, an editor's backups (main.lua~) and saved games are not the cartridge */
        if (e->d_name[0] == '.' || e->d_name[n - 1] == '~' || strstr(e->d_name, ".sav")) continue;
        char p[PATH_MAX];
        if (snprintf(p, sizeof p, "%s/%s", path, e->d_name) < (int)sizeof p) h += look_at(p, depth + 1);   /* +: in any order */
    }
    closedir(d);
    return h;
}

static void print_stopped(void) {
    if (!kb_session_failed(R.s) || R.printed_error) return;
    R.printed_error = true;
    fprintf(stderr, "kirabako-run: %s stopped:\n%s\n", kb_session_info(R.s)->name, kb_session_error(R.s));
}

/* what went wrong, where a person sees it: a shared Windows game has no console */
static void show_error(const char *text) {
    fprintf(stderr, "kirabako-run: %s\n", text);
#ifdef _WIN32
    if (!kb_win_has_console() && !START.quiet) kb_win_message("Kirabako", text);
#endif
}

/* The session starts inside the engine's main loop (kb_run resets palette and draw state first). The first time main()
 * has opened the cartridge; after a reset (F5) or a change (--watch) it is opened again, as it is on the disk now. */
static bool init(void *u) {
    (void)u;
    R.hold = 0;
    R.printed_error = false;
    R.error[0] = '\0';
    if (R.watch) R.seen = R.pending = look_at(START.path, 0);
    if (!START.cart) {
        kb_cart_result r;
        START.cart = kb_cart_open(START.path, &r, START.err, sizeof START.err);
        if (START.cart && r == KB_CART_UNSUPPORTED) { kb_cart_close(START.cart); START.cart = NULL; }
    }
    R.s = START.cart ? kb_session_start(START.cart, &START.opts, START.err, sizeof START.err) : NULL;
    START.cart = NULL;
    if (!R.s) {
        show_error(START.err);
        if (!R.started) return false;
        snprintf(R.error, sizeof R.error, "%s", START.err);   /* it ran before: say so on the screen and wait for the next try */
        return true;
    }
    R.started = true;
    print_stopped();
    return true;
}

static void shutdown_game(void *u) {
    (void)u;
    R.failed = !R.s || kb_session_failed(R.s);
    kb_session_end(R.s);
    R.s = NULL;
}

static void update(void *u) {
    R.hold = kb_btn(KB_BTN_START) && kb_btn(KB_BTN_SELECT) ? R.hold + 1 : 0;
    if (R.hold >= 60 || kb_session_quit_requested(R.s)) { kb_quit(); return; }
    if (R.watch && ++R.look >= 15) {   /* four times a second */
        R.look = 0;
        uint64_t now = look_at(START.path, 0);
        bool settled = now == R.pending;   /* the same twice: whatever is writing has finished */
        R.pending = now;
        if (now != R.seen && settled) {
            fprintf(stderr, "kirabako-run: the files changed: starting again\n");
            shutdown_game(u);
            kb_engine_init();
            init(u);
            return;
        }
    }
    kb_session_update(R.s);
    print_stopped();
}
static void draw(void *u) {
    (void)u;
    if (CAP.hal && kb_get_stats()->frame > 0) capture(kb_get_stats()->frame - 1);
    if (R.s) kb_session_draw(R.s);
    else kb_runtime_draw_error("CANNOT START", "", R.error, R.watch ? "SAVE THE FILE TO TRY AGAIN" : "F5: TRY AGAIN");
}

static bool standalone_save_dir(char *out, size_t cap, bool make);
/* "300", and nothing else: no sign, no letters after it */
static bool whole_number(const char *s, uint64_t least, uint64_t most, uint64_t *out) {
    uint64_t v = 0;
    if (!s[0]) return false;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || v > (UINT64_MAX - (uint64_t)(*s - '0')) / 10) return false;
        v = v * 10 + (uint64_t)(*s - '0');
    }
    *out = v;
    return v >= least && v <= most;
}

static void usage(void) {
    char saves[PATH_MAX];
    printf("kirabako-run %s — run a Kirabako cartridge\n"
           "usage: kirabako-run [options] CARTRIDGE (folder or .kbx)\n"
           "  --no-native             refuse native (compiled C) cartridges (they run by default; env KIRABAKO_ALLOW_NATIVE=0)\n"
           "  --watch                 start the game again whenever one of its files is saved\n"
           "  --save-dir DIR          where kb.save() writes (default: %s)\n"
           "  --no-save               kb.save() keeps nothing and returns false (the default with --headless)\n"
           "  --seed N                random seed for kb.rnd (default: from the clock)\n"
           "  --scale N               window scale (default 3)\n"
           "  --headless              no window (tests/CI); stops after 300 frames unless --frames says otherwise\n"
           "  --frames N              exit after N frames\n"
           "  --screenshot FILE       write the final frame as PNG on exit\n"
           "  --validate-every-frame  check every frame against the five-colour rule; exit 1 on a violation\n"
           "  --press LIST            headless: hold buttons, e.g. A@10-20,RIGHT@30-90 (frame ranges)\n"
           "  --press-file FILE       headless: the same list read from a file (commas, spaces or new lines)\n"
           "  --sheet FILE            headless: one PNG with a picture every --every frames, left to right, 4 in a row (40 at most)\n"
           "  --shots DIR             headless: the same pictures as separate files, DIR/frame-000060.png ...\n"
           "  --every N               how many frames between those pictures (default 60, one second)\n"
           "  --wav FILE              headless: write the game's sound as a WAV file\n"
           "  --report                headless: print the time a frame takes and how loud the sound got\n"
           "In the window: arrows, Z = A, X = B, C = C, A = L, S = R, Return = START, Right Shift = SELECT; F5 starts the game again.\n",
           KB_VERSION_STRING, standalone_save_dir(saves, sizeof saves, false) ? saves : "none, saving is off");
}

/* --press "A@10-20,RIGHT@30-90" → a headless input script */
static int parse_press(const char *spec, kb_buttons *script, int max) {
    int last = 0;
    size_t len = strlen(spec);
    char *buf = malloc(len + 1);   /* scripts recorded from a run can be long */
    if (!buf) return -1;
    memcpy(buf, spec, len + 1);
    for (char *tok = strtok(buf, ", \n\r\t"); tok; tok = strtok(NULL, ", \n\r\t")) {
        char name[16];
        int a, b;
        int btn = -1;
        if (sscanf(tok, "%15[A-Za-z]@%d-%d", name, &a, &b) != 3 || a < 0 || b < a || b >= max ||
            (btn = kb_button_from_name(name)) < 0) {
            fprintf(stderr, "--press: \"%s\" is not BUTTON@FROM-TO, like A@10-20 (frames 0..%d; buttons UP DOWN LEFT RIGHT A B C L R START SELECT)\n", tok, max - 1);
            free(buf);
            return -1;
        }
        for (int f = a; f <= b; f++) script[f] |= KB_BTN_MASK(btn);
        if (b + 1 > last) last = b + 1;
    }
    free(buf);
    return last;
}

/* ---- a standalone game (Kirabako Studio's "Make for sharing"): the player with the game beside it ---- */

/* game.kbx (or a game folder) in a Mac app's Resources, or next to the program */
static bool find_bundled(const char *argv0, char *out, size_t cap) {
    char d[PATH_MAX];
    if (!tool_exe_dir(argv0, d, sizeof d)) return false;
    const char *tries[] = { "../Resources/game.kbx", "../Resources/game", "game.kbx", "game" };
    for (size_t i = 0; i < sizeof tries / sizeof *tries; i++) {
        snprintf(out, cap, "%s/%s", d, tries[i]);
        struct stat st;
        if (stat(out, &st) == 0) return true;
    }
    return false;
}

/* where a game keeps its saved games when --save-dir does not say: ~/Library/Application Support/Kirabako/saves on a Mac,
 * $XDG_DATA_HOME/kirabako/saves (~/.local/share/kirabako/saves) on Linux, %APPDATA%/Kirabako/saves on Windows;
 * KIRABAKO_SAVE_DIR replaces it */
static bool standalone_save_dir(char *out, size_t cap, bool make) {
    const char *env = getenv("KIRABAKO_SAVE_DIR");
    if (env && env[0]) snprintf(out, cap, "%s", env);
    else {
#ifdef _WIN32
        char base[900];
        if (!kb_win_known_folder(KB_WIN_ROAMING, base, sizeof base)) return false;
        snprintf(out, cap, "%s/Kirabako/saves", base);
#else
        const char *home = getenv("HOME");
        if (!home || !home[0]) return false;
#ifdef __APPLE__
        snprintf(out, cap, "%s/Library/Application Support/Kirabako/saves", home);
#else
        const char *xdg = getenv("XDG_DATA_HOME");
        if (xdg && xdg[0] == '/') snprintf(out, cap, "%s/kirabako/saves", xdg);
        else snprintf(out, cap, "%s/.local/share/kirabako/saves", home);
#endif
#endif
    }
    return !make || kb_platform_mkdirs(out);
}

int main(int argc, char **argv) {
    kb_platform_args(&argc, &argv);
    const char *path = NULL, *press = NULL;
    bool headless = false, validate = false, no_save = false, tell_saves = false;
    kb_session_opts o = kb_session_opts_default();
    o.seed = (uint64_t)time(NULL);
    o.allow_native = true;   /* C cartridges run out of the box, like Lua ones */
    kb_config cfg;
    uint64_t frames = 0;
    const char *shot = NULL, *wav = NULL;
    bool report = false;
    int every = 60;
    int scale = 3;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *next = i + 1 < argc ? argv[i + 1] : NULL;
#define NEED() do { if (!next) { fprintf(stderr, "%s needs a value\n", a); return 2; } i++; } while (0)
#define NUMBER(to, least, most) do { \
        uint64_t v_; \
        NEED(); \
        if (!whole_number(next, (least), (most), &v_)) { fprintf(stderr, "%s: a whole number from %llu to %llu, not \"%s\"\n", a, (unsigned long long)(least), (unsigned long long)(most), next); return 2; } \
        (to) = v_; } while (0)
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) { usage(); return 0; }
        else if (!strcmp(a, "--allow-native")) o.allow_native = true;   /* (the default) */
        else if (!strcmp(a, "--no-native")) o.allow_native = false;
        else if (!strcmp(a, "--save-dir")) { NEED(); o.save_dir = next; }
        else if (!strcmp(a, "--no-save")) no_save = true;
        else if (!strcmp(a, "--watch")) R.watch = true;
        else if (!strcmp(a, "--seed")) NUMBER(o.seed, 0, UINT64_MAX);
        else if (!strcmp(a, "--scale")) NUMBER(scale, 1, 32);
        else if (!strcmp(a, "--headless")) headless = true;
        else if (!strcmp(a, "--frames")) NUMBER(frames, 1, 1000000000000);
        else if (!strcmp(a, "--screenshot")) { NEED(); shot = next; }
        else if (!strcmp(a, "--sheet")) { NEED(); CAP.sheet = next; }
        else if (!strcmp(a, "--shots")) { NEED(); CAP.dir = next; }
        else if (!strcmp(a, "--every")) NUMBER(every, 1, 1000000000);
        else if (!strcmp(a, "--wav")) { NEED(); wav = next; }
        else if (!strcmp(a, "--report")) report = true;
        else if (!strcmp(a, "--validate-every-frame")) validate = true;
        else if (!strcmp(a, "--press")) { NEED(); press = next; }
        else if (!strcmp(a, "--press-file")) {
            NEED();
            FILE *f = fopen(next, "rb");
            if (!f) { fprintf(stderr, "--press-file: cannot open %s\n", next); return 2; }
            static char text[1 << 20];
            size_t n = fread(text, 1, sizeof text - 1, f);
            fclose(f);
            if (n == sizeof text - 1) { fprintf(stderr, "--press-file: %s is larger than 1 MB\n", next); return 2; }
            text[n] = 0;
            press = text;
        }
        else if (!strncmp(a, "-psn_", 5)) continue;   /* older macOS adds this when an app is opened from the Finder */
        else if (a[0] == '-') { fprintf(stderr, "unknown option %s (try --help)\n", a); return 2; }
        else if (path) { fprintf(stderr, "one cartridge at a time: %s, then %s (a path with spaces needs quotes)\n", path, a); return 2; }
        else path = a;
#undef NEED
#undef NUMBER
    }
    static char bundled[PATH_MAX + 64], saves[PATH_MAX];
    bool standalone = !path && find_bundled(argv[0], bundled, sizeof bundled);
    if (standalone) path = bundled;
    if (no_save) o.save_dir = NULL;
    else if (o.save_dir) {
        if (!kb_platform_mkdirs(o.save_dir)) { fprintf(stderr, "--save-dir: cannot create %s\n", o.save_dir); return 2; }
    } else if (path && (standalone || !headless) && standalone_save_dir(saves, sizeof saves, true)) {
        o.save_dir = saves;   /* a game someone plays saves; a test run (--headless) starts the same every time */
        tell_saves = !standalone;
    }
    if (press && !headless) { fprintf(stderr, "--press and --press-file need --headless\n"); return 2; }
    if ((CAP.sheet || CAP.dir || wav || report) && !headless) { fprintf(stderr, "--sheet, --shots, --wav and --report need --headless\n"); return 2; }
    START.quiet = headless;
#ifdef _WIN32
    if (!path && !kb_win_has_console() && !headless) { show_error("The game is missing: game.kbx must be in the same folder as this program."); return 2; }
#endif
    if (!path) { usage(); return 2; }
    const char *an = getenv("KIRABAKO_ALLOW_NATIVE");
    if (an && !strcmp(an, "1")) o.allow_native = true;
    if (an && !strcmp(an, "0")) o.allow_native = false;

    kb_hal *hal;
    if (headless) hal = kb_hal_headless();
    else {
#ifdef KIRABAKO_HAVE_SDL2
        hal = kb_hal_sdl2();
#else
        fprintf(stderr, "this build has no SDL2; use --headless\n");
        return 2;
#endif
    }
    cfg = kb_config_default(hal);
    cfg.hal_config.title = "Kirabako";
    cfg.hal_config.window_scale = scale;
    cfg.max_frames = frames;
    if (!headless) cfg.present.scale_mode = KB_SCALE_FIT;   /* the picture fills the window at any size (F6: whole pixels only) */
    cfg.screenshot_at_exit = shot;
    if (validate) cfg.validate = KB_VALIDATE_EVERY_FRAME;
    static kb_buttons script[100000];
    if (headless) {
        cfg.fixed_step_no_sleep = true;
        if (!cfg.max_frames) cfg.max_frames = 300;
        kb_hal_headless_set_audio(hal, true);   /* time in the sound moves on with the frames */
        if (press) {
            int n = parse_press(press, script, (int)(sizeof script / sizeof *script));
            if (n < 0) return 2;
            kb_hal_headless_script(hal, script, n);
        }
    }
    FILE *rec = NULL;
    if (headless) {
        CAP.hal = hal;
        CAP.every = CAP.sheet || CAP.dir ? every : 0;
        if (CAP.dir && !kb_platform_mkdirs(CAP.dir)) { fprintf(stderr, "cannot create %s\n", CAP.dir); return 2; }
        if (wav) {
            rec = fopen(wav, "wb");
            if (!rec) { fprintf(stderr, "cannot write %s\n", wav); return 2; }
            wav_header(rec, 0);
            kb_hal_headless_record(hal, rec);
        }
    }
    kb_engine_init();
    char err[256] = "";
    kb_cart_result r;
    kb_cart *c = kb_cart_open(path, &r, err, sizeof err);
    if (!c || r == KB_CART_UNSUPPORTED) {
        char line[PATH_MAX + 400];
        char folder[PATH_MAX];
        const char *rel;
        if (!c && r == KB_CART_NO_MANIFEST && tool_cart_of(path, folder, sizeof folder, &rel))
            snprintf(line, sizeof line, "%s is a file of a cartridge; run its folder: kirabako-run \"%s\"", path, folder);
        else if (!c && r == KB_CART_NO_MANIFEST)
            snprintf(line, sizeof line, "%s: %s; a cartridge is a folder with a manifest.json in it, or a .kbx (kirabako-new makes a new one)", path, err);
        else if (!c) snprintf(line, sizeof line, "%s: %s (%s)", path, err, kb_cart_result_name(r));
        else snprintf(line, sizeof line, "%s: %s", path, err);
        show_error(line);
        kb_cart_close(c);
        return 1;
    }
    if (tell_saves) fprintf(stderr, "kirabako-run: saved games are in %s\n", saves);
    static char title[64];
    snprintf(title, sizeof title, "%s", kb_cart_info(c)->name);
    cfg.hal_config.title = title;
    if (R.watch) o.presence_check = INT_MAX;   /* a saved manifest.json is a change, not a card pulled out */
    START.cart = c;
    START.path = path;
    START.opts = o;
    kb_app app = { title, NULL, init, update, draw, shutdown_game };
    int rc = kb_run(&app, &cfg);
    if (CAP.hal && kb_get_stats()->frame > 0) capture(kb_get_stats()->frame - 1);
    if (rec) {
        kb_hal_headless_record(hal, NULL);
        long n = ftell(rec);
        rewind(rec);
        wav_header(rec, n > 44 ? (uint32_t)(n - 44) : 0);
        if (fclose(rec) != 0) fprintf(stderr, "kirabako-run: could not write %s\n", wav);
    }
    if (CAP.sheet && CAP.n && kb_png_write(CAP.sheet, CAP.px, SHEET_COLS * (KB_SCREEN_W + 4), (CAP.n + SHEET_COLS - 1) / SHEET_COLS * (KB_SCREEN_H + 4)) != 0)
        fprintf(stderr, "kirabako-run: could not write %s\n", CAP.sheet);
    free(CAP.px);
    if (report) printf("frames=%llu  time per frame: average %.2f ms, worst %.2f ms  loudest sound: %d%%\n", (unsigned long long)kb_get_stats()->frame,
                       CAP.ms_n ? CAP.ms_sum / (double)CAP.ms_n : 0.0, CAP.ms_max, CAP.peak * 100 / 32767);
    if (!R.started) { kb_cart_close(START.cart); return 1; }
    if (rc != 0) return 1;
    if (validate) {
        const kb_stats *st = kb_get_stats();
        printf("frames=%llu validated=%u failed=%u -> %s\n", (unsigned long long)st->frame, (unsigned)st->validated_frames,
               (unsigned)st->failed_frames, st->failed_frames ? "FAIL" : "PASS");
        if (st->failed_frames) return 1;
    }
    return R.failed ? 3 : 0;
}

/* Kirabako OS: library + settings models, persistence, and full UI sessions driven by scripted input
 * on the headless HAL (every frame validated against the five-colour rule). */
#include "kb_test.h"
#include "os.h"
#include "os_themes.h"
#include "os_ui.h"

#define B(x) KB_BTN_MASK(KB_BTN_##x)

/* ------------------------------------------------------------ model tests */
static void check_invariants(const os_library *L) {
    int sys = 0;
    for (int f = 0; f < L->nfolders; f++) sys += L->folders[f].system;
    CHECK_EQ(sys, 1);
    for (int k = 0; k < L->nitems; k++) CHECK(L->items[k].folder >= 0 && L->items[k].folder < L->nfolders);
}

static void test_library_defaults_and_builtins(void) {
    os_library L;
    os_lib_init_defaults(&L);
    CHECK_EQ(L.nfolders, 5);
    CHECK(strcmp(L.folders[0].name, "Games") == 0 && strcmp(L.folders[4].name, "Unsorted") == 0);
    CHECK(L.folders[4].system && !L.folders[0].system);
    os_builtins_register(&L);
    os_builtins_register(&L);   /* idempotent */
    CHECK_EQ(L.nitems, os_builtin_count());
    CHECK_EQ(L.items[os_lib_item_find(&L, "builtin.star-catcher")].folder, os_lib_folder_find(&L, "Games"));
    CHECK_EQ(L.items[os_lib_item_find(&L, "builtin.sketch-pad")].folder, os_lib_folder_find(&L, "applications"));
    CHECK_EQ(L.items[os_lib_item_find(&L, "builtin.palette-lab")].folder, os_lib_folder_find(&L, "Demos"));
    check_invariants(&L);
}

static void test_folders_create_rename_delete(void) {
    os_library L;
    os_lib_init_defaults(&L);
    os_builtins_register(&L);
    int demos = os_lib_folder_find(&L, "Demos");
    int lab = os_lib_item_find(&L, "builtin.palette-lab");
    int f = os_lib_folder_create(&L, "Favourites");
    CHECK_EQ(f, 4);                                   /* inserted before Unsorted */
    CHECK(L.folders[L.nfolders - 1].system);
    CHECK_EQ(L.items[lab].folder, demos);             /* indices before the insert point unchanged */
    CHECK_EQ(os_lib_folder_create(&L, "favourites"), -1);   /* duplicate (case-insensitive) */
    CHECK_EQ(os_lib_folder_create(&L, ""), -1);
    CHECK_EQ(os_lib_folder_create(&L, "This name is far too long"), -1);
    CHECK_EQ(os_lib_folder_create(&L, "tab\there"), -1);
    CHECK(os_lib_folder_rename(&L, f, "Faves"));
    CHECK(!os_lib_folder_rename(&L, f, "Games"));     /* taken */
    int u = os_lib_folder_unsorted(&L);
    CHECK(!os_lib_folder_rename(&L, u, "Misc"));
    CHECK_EQ(os_lib_folder_delete(&L, u), -1);        /* Unsorted cannot be deleted */
    CHECK(os_lib_item_move(&L, lab, f));
    int before = L.nitems;
    CHECK_EQ(os_lib_folder_delete(&L, f), 1);         /* the software moves, it is not deleted */
    CHECK_EQ(L.nitems, before);
    CHECK_EQ(L.items[lab].folder, os_lib_folder_unsorted(&L));
    /* deleting a default folder with software keeps all software too */
    int games = os_lib_folder_find(&L, "Games");
    int in_games = os_lib_folder_count(&L, games);
    CHECK(in_games >= 1);
    CHECK_EQ(os_lib_folder_delete(&L, games), in_games);
    CHECK_EQ(L.nitems, before);
    check_invariants(&L);
    for (int i = 0; i < 40; i++) { char n[16]; snprintf(n, sizeof n, "F%d", i); os_lib_folder_create(&L, n); }
    CHECK_EQ(L.nfolders, OS_MAX_FOLDERS);
    check_invariants(&L);
}

static void test_items_rename_move_sort(void) {
    os_library L;
    os_lib_init_defaults(&L);
    os_item p;
    memset(&p, 0, sizeof p);
    p.builtin = -1;
    const char *names[4] = { "zeta", "Alpha", "mid", "Beta" };
    os_sw_type types[4] = { OS_SW_DEMO, OS_SW_GAME, OS_SW_UTILITY, OS_SW_APP };
    for (int i = 0; i < 4; i++) {
        snprintf(p.id, sizeof p.id, "test.%d", i);
        snprintf(p.name, sizeof p.name, "%s", names[i]);
        p.type = types[i];
        CHECK_EQ(os_lib_add_item(&L, &p, "Testing"), i);
    }
    int f = os_lib_folder_find(&L, "Testing");
    CHECK(f >= 0);
    int idx[8];
    CHECK_EQ(os_lib_folder_items(&L, f, idx, 8), 4);
    CHECK(strcmp(L.items[idx[0]].name, "Alpha") == 0 && strcmp(L.items[idx[3]].name, "zeta") == 0);
    L.sort = OS_SORT_TYPE;
    os_lib_folder_items(&L, f, idx, 8);
    CHECK_EQ(L.items[idx[0]].type, OS_SW_GAME);
    CHECK_EQ(L.items[idx[3]].type, OS_SW_UTILITY);
    L.sort = OS_SORT_RECENT;
    os_lib_mark_played(&L, 2);
    os_lib_mark_played(&L, 0);
    os_lib_folder_items(&L, f, idx, 8);
    CHECK_EQ(idx[0], 0); CHECK_EQ(idx[1], 2);
    CHECK(os_lib_item_rename(&L, 1, "Renamed"));
    CHECK(strcmp(L.items[1].original_name, "Alpha") == 0);
    CHECK(!os_lib_item_rename(&L, 1, "bad\tname"));
    CHECK(os_lib_item_rename(&L, 1, ""));
    CHECK(strcmp(L.items[1].name, "Alpha") == 0);
    CHECK(!os_lib_item_move(&L, 1, 99));
    CHECK(!os_lib_item_move(&L, 99, 0));
    char clean[OS_NAME_MAX];
    os_name_sanitize("  hi\x01 there\x7f  ", clean, sizeof clean);
    CHECK(strcmp(clean, "hi there") == 0);
}

static void test_library_persistence(void) {
    os_library A, Bl;
    os_lib_init_defaults(&A);
    os_builtins_register(&A);
    int fav = os_lib_folder_create(&A, "My Stuff");
    int sk = os_lib_item_find(&A, "builtin.sketch-pad");
    os_lib_item_move(&A, sk, fav);
    os_lib_item_rename(&A, sk, "Doodles");
    os_lib_mark_played(&A, sk);
    A.sort = OS_SORT_RECENT;
    A.last_folder = fav; A.last_index = 0;
    os_lib_folder_delete(&A, os_lib_folder_find(&A, "Utilities"));
    char buf[8192];
    int n = os_lib_save(&A, buf, sizeof buf);
    CHECK(n > 0);
    os_lib_init_defaults(&Bl);
    os_builtins_register(&Bl);
    CHECK(os_lib_load(&Bl, buf, (size_t)n));
    CHECK_EQ(Bl.nfolders, A.nfolders);
    for (int i = 0; i < A.nfolders; i++) CHECK(strcmp(A.folders[i].name, Bl.folders[i].name) == 0);
    int sk2 = os_lib_item_find(&Bl, "builtin.sketch-pad");
    CHECK(strcmp(Bl.items[sk2].name, "Doodles") == 0);
    CHECK(strcmp(Bl.folders[Bl.items[sk2].folder].name, "My Stuff") == 0);
    CHECK_EQ(Bl.sort, OS_SORT_RECENT);
    CHECK_EQ(Bl.last_folder, A.last_folder);
    CHECK_EQ(Bl.items[sk2].last_played, 1);
    check_invariants(&Bl);
    /* unknown ids ignored, missing Unsorted appended, bad header rejected */
    const char *t = "kirabako-library\t1\nfolder\t0\tOnly\nitem\tgone.software\t0\t5\tX\nlast\t9\t9\n";
    os_lib_init_defaults(&Bl); os_builtins_register(&Bl);
    CHECK(os_lib_load(&Bl, t, strlen(t)));
    CHECK_EQ(Bl.nfolders, 2);
    CHECK_EQ(Bl.last_folder, -1);
    check_invariants(&Bl);
    for (int k = 0; k < Bl.nitems; k++) CHECK(Bl.items[k].folder == os_lib_folder_unsorted(&Bl));   /* their folders vanished */
    os_lib_init_defaults(&Bl);
    CHECK(!os_lib_load(&Bl, "garbage", 7));
    CHECK_EQ(Bl.nfolders, 5);
}

static void test_library_load_fuzz(void) {
    os_library A, Bl;
    os_lib_init_defaults(&A);
    os_builtins_register(&A);
    os_lib_folder_create(&A, "Extra");
    char base[8192], f[8192];
    int n = os_lib_save(&A, base, sizeof base);
    for (int it = 0; it < 3000; it++) {
        memcpy(f, base, (size_t)n);
        for (int k = 0; k < 1 + (int)(kbt_rand() % 10); k++) f[kbt_rand() % (uint32_t)n] = (char)(kbt_rand() & 0xFF);
        os_lib_init_defaults(&Bl);
        os_builtins_register(&Bl);
        os_lib_load(&Bl, f, (size_t)(kbt_rand() % (uint32_t)(n + 1)));
        check_invariants(&Bl);
        CHECK_EQ(Bl.nitems, A.nitems);   /* loading can never remove software */
        if (kbt_failures) break;
    }
}

static void test_settings(void) {
    os_settings s, t;
    os_settings_defaults(&s);
    CHECK_EQ(s.theme, 0);
    s.theme = kb_theme_find("Cotton Candy"); s.master = 3; s.music = 10; s.sfx = 0; s.mute = true;
    char buf[2048];
    int n = os_settings_save(&s, buf, sizeof buf);
    CHECK(n > 0 && strstr(buf, "theme = Cotton Candy"));
    os_settings_defaults(&t);
    os_settings_load(&t, buf, (size_t)n);
    CHECK(t.theme == s.theme && t.master == 3 && t.music == 10 && t.sfx == 0 && t.mute);
    const char *junk = "theme = Durian\nmaster = 99\nmusic = -4\nsfx = loud\nwhat\n=\nmute=1\n";
    os_settings_defaults(&t);
    os_settings_load(&t, junk, strlen(junk));
    CHECK(t.theme == 0 && t.master == OS_VOL_STEPS && t.music == 0 && t.sfx == 8 && t.mute);
    os_settings_apply(&s);
    CHECK_EQ(kb_os_palette_theme(), s.theme);
    CHECK(kb_audio_master() > 0.29f && kb_audio_master() < 0.31f);
    CHECK(kb_audio_muted());
    os_settings_defaults(&s);
    os_settings_apply(&s);
}

/* -------------------------------------------------------- scripted sessions */
static kb_buttons S[6000];
static int SN;
static void reset_script(void) { SN = 0; }
static void idle(int n) { while (n-- > 0 && SN < 6000) S[SN++] = 0; }
static void tap(kb_buttons m) { if (SN + 4 > 6000) return; S[SN++] = m; S[SN++] = m; S[SN++] = 0; S[SN++] = 0; }
static void taps(kb_buttons m, int n) { while (n-- > 0) tap(m); }
static void hold(kb_buttons m, int n) { while (n-- > 0 && SN < 6000) S[SN++] = m; idle(3); }

static const char *DATA = "test_os_data";

typedef struct { bool saw_app; char app_palette[32]; os_scene scene_at_launch; } probe;
static probe P;
static void probe_hook(void *u, kb_hal *hal, kb_hal_input *in) {
    (void)u; (void)hal;
    static os_scene last = OS_SCENE_COUNT;
    static int f;
    f++;
    if (getenv("KB_TRACE") && (os_current_scene() != last || in->buttons)) {
        const os_library *L = os_library_get();
        fprintf(stderr, "  f%-4d %-8s btn=%03x modal=%d nf=%d last=%d/%d\n", f, os_scene_name(os_current_scene()), in->buttons, os_modal_active(), L->nfolders, L->last_folder, L->last_index);
        last = os_current_scene();
    }
    if (os_running_app_id()) { P.saw_app = true; snprintf(P.app_palette, sizeof P.app_palette, "%s", kb_palette_get()->name); }
}

static void run_os(bool dev, int extra) {
    os_config oc = { .data_dir = DATA, .force_dev_mode = dev };
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_script(hal, S, SN);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = (uint64_t)(SN + extra);
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    cfg.hooks.host = probe_hook;
    memset(&P, 0, sizeof P);
    kb_app app = os_app(&oc);
    CHECK_EQ(kb_run(&app, &cfg), 0);
    const kb_stats *st = kb_get_stats();
    CHECK_EQ(st->validated_frames, st->frame);
    CHECK_EQ(st->failed_frames, 0);
    CHECK_EQ(kb_violations()->total, 0);
    kb_hal_headless_script(hal, NULL, 0);
}

static void fresh_data(void) {
    kb_platform_mkdirs(DATA);
    char p[256];
    snprintf(p, sizeof p, "%s/settings.cfg", DATA); remove(p);
    snprintf(p, sizeof p, "%s/library.cfg", DATA); remove(p);
}

static char *read_data(const char *name) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", DATA, name);
    size_t n;
    return os_file_read(p, 65536, &n);
}

/* Palette Studio keeps palettes in the OS data folder */
static void ps_step(const kb_app *a, kb_buttons b) {
    static int16_t mix[2048];
    kb_input_update(b);
    if (a->update) a->update(a->user);
    kb_target(NULL);
    kb_draw_state_reset();
    if (a->draw) a->draw(a->user);
    kb_audio_mix(mix, 735);
}
static void ps_tap(const kb_app *a, kb_buttons b) { ps_step(a, b); ps_step(a, 0); }

static void test_palette_studio_saves(void) {
    fresh_data();
    char p[256];
    snprintf(p, sizeof p, "%s/palettes.txt", DATA); remove(p);
    reset_script();
    idle(5);
    run_os(false, 0);                       /* the OS session sets up the data folder */
    char path[600];
    CHECK(os_data_file("palettes.txt", path, sizeof path));
    CHECK(!os_data_file("../escape.txt", path, sizeof path));
    CHECK(!os_data_file("a/b.txt", path, sizeof path));
    kb_engine_init();
    kb_app a = os_app_palette_studio();
    CHECK(a.init(a.user));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));      /* slot 0 red + 1 */
    ps_tap(&a, KB_BTN_MASK(KB_BTN_START));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));      /* Save as new */
    ps_tap(&a, KB_BTN_MASK(KB_BTN_START));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));      /* again: My Palette 2 */
    char *txt = read_data("palettes.txt");
    CHECK(txt != NULL);
    if (txt) {
        CHECK(strstr(txt, "My Palette 1|#") != NULL);
        CHECK(strstr(txt, "My Palette 2|#") != NULL);
        free(txt);
    }
    kb_palette saved = *kb_palette_get();
    /* change it, then load the first one back (START, Load saved, A) */
    for (int i = 0; i < 30; i++) ps_step(&a, KB_BTN_MASK(KB_BTN_B));
    ps_tap(&a, 0);
    ps_tap(&a, KB_BTN_MASK(KB_BTN_START));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_DOWN));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_DOWN));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));      /* list opens on the current one (My Palette 2) */
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));
    CHECK_EQ(kb_palette_get()->colors[0].r, saved.colors[0].r);
    CHECK(!strcmp(kb_palette_get()->name, "My Palette 2"));
    /* export, then delete My Palette 2 */
    ps_tap(&a, KB_BTN_MASK(KB_BTN_START));
    for (int i = 0; i < 5; i++) ps_tap(&a, KB_BTN_MASK(KB_BTN_DOWN));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));
    char *snip = read_data("palette-my-palette-2.json");
    CHECK(snip && !strncmp(snip, "\"palette\": [\"#", 14));
    free(snip);
    ps_tap(&a, KB_BTN_MASK(KB_BTN_START));
    for (int i = 0; i < 6; i++) ps_tap(&a, KB_BTN_MASK(KB_BTN_DOWN));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));      /* confirm */
    txt = read_data("palettes.txt");
    CHECK(txt && strstr(txt, "My Palette 1|") && !strstr(txt, "My Palette 2|"));
    free(txt);
    a.shutdown(a.user);
    /* a fresh start reads the list back */
    CHECK(a.init(a.user));
    a.shutdown(a.user);
    kb_audio_stop_all();
}

static void put_data(const char *name, const char *text) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", DATA, name);
    FILE *f = fopen(p, "wb");
    CHECK(f != NULL);
    if (f) { fputs(text, f); fclose(f); }
}

/* lines Palette Studio cannot use itself are somebody's all the same; L/R must not drop unsaved colours at one press */
static void test_palette_studio_loses_nothing(void) {
    fresh_data();
    put_data("palettes.txt", "Mine|#101010 #202020 #303030 #404040 #505050\r\nShort|#f80 #123 #456 #789 #abc\n# a note\n"
                             "Plain|111111 222222 333333 444444 555555");
    reset_script();
    idle(5);
    run_os(false, 0);
    kb_engine_init();
    kb_app a = os_app_palette_studio();
    CHECK(a.init(a.user));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));
    kb_palette mine = *kb_palette_get();
    ps_tap(&a, KB_BTN_MASK(KB_BTN_R));      /* a warning only */
    CHECK(!memcmp(mine.colors, kb_palette_get()->colors, sizeof mine.colors));
    for (int i = 0; i < 200; i++) ps_step(&a, 0);
    for (int i = 0; i < 90; i++) ps_step(&a, KB_BTN_MASK(KB_BTN_R));   /* held is still one press */
    ps_step(&a, 0);
    CHECK(!memcmp(mine.colors, kb_palette_get()->colors, sizeof mine.colors));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_START));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));      /* Save as new */
    ps_tap(&a, KB_BTN_MASK(KB_BTN_R));      /* saved: on to the next theme at once */
    CHECK(memcmp(mine.colors, kb_palette_get()->colors, sizeof mine.colors) != 0);
    ps_tap(&a, KB_BTN_MASK(KB_BTN_A));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_R));
    ps_tap(&a, KB_BTN_MASK(KB_BTN_R));      /* pressed again on purpose */
    CHECK(kb_theme_find(kb_palette_get()->name) >= 0);
    a.shutdown(a.user);
    char *t = read_data("palettes.txt");
    CHECK(t && strstr(t, "Mine|#101010 #202020 #303030 #404040 #505050") && strstr(t, "Plain|#111111 #222222 #333333 #444444 #555555"));
    CHECK(t && strstr(t, "Short|#f80 #123 #456 #789 #abc") && strstr(t, "# a note") && strstr(t, "My Palette 1|"));
    free(t);
    char p[256];
    snprintf(p, sizeof p, "%s/palettes.txt", DATA); remove(p);
    kb_audio_stop_all();
}

/* text in every tone the OS uses stands out from what is behind it, whatever five colours are the theme */
static void test_text_is_readable_in_any_theme(void) {
    static const uint32_t odd[][5] = {
        { 0x000000, 0x080808, 0x101010, 0x181818, 0xffffff }, { 0x000000, 0xe0e0e0, 0xe8e8e8, 0xf0f0f0, 0xffffff },
        { 0x202020, 0x232323, 0x262626, 0x292929, 0x2c2c2c }, { 0x000000, 0x000000, 0xffffff, 0xffffff, 0xffffff },
        { 0x404040, 0x404040, 0x404040, 0x404040, 0x404040 },
    };
    static const kb_color on[][2] = { { UI_PAPER, UI_DARK }, { UI_PAPER, UI_MID }, { UI_LIGHT, UI_INK }, { UI_LIGHT, UI_DARK },
                                      { UI_LIGHT, UI_MID }, { UI_DARK, UI_PAPER }, { UI_DARK, UI_LIGHT } };
    int no = (int)(sizeof odd / sizeof *odd);
    for (int t = 0; t < kb_theme_count() + no; t++) {
        kb_palette p;
        if (t < kb_theme_count()) p = *kb_theme_get(t);
        else { const uint32_t *c = odd[t - kb_theme_count()]; p = kb_palette_make("odd", c[0], c[1], c[2], c[3], c[4]); }
        kb_palette_set(&p);
        for (size_t k = 0; k < sizeof on / sizeof *on; k++) {
            float bg = kb_rgb_luma(p.colors[on[k][0]]), ink = kb_rgb_luma(p.colors[UI_INK]), paper = kb_rgb_luma(p.colors[UI_PAPER]);
            float got = kb_rgb_luma(p.colors[ui_tone(on[k][0], on[k][1])]);
            float a = bg - ink < 0 ? ink - bg : bg - ink, b = bg - paper < 0 ? paper - bg : bg - paper, g = got - bg < 0 ? bg - got : got - bg;
            CHECK(g >= 0.399f * (a > b ? a : b));
        }
    }
    kb_palette_set(kb_theme_get(KB_THEME_DEFAULT));   /* ... and the usual look stays as it was */
    CHECK_EQ(ui_tone(UI_PAPER, UI_DARK), UI_DARK);
    CHECK_EQ(ui_tone(UI_PAPER, UI_MID), UI_MID);
    CHECK_EQ(ui_tone(UI_DARK, UI_LIGHT), UI_LIGHT);
}

static void test_text_wrap(void) {
    CHECK_EQ(ui_text_wrap("one\ntwo\n\nfour", 0, 0, 30, 9, UI_INK), 4);
    CHECK_EQ(ui_text_wrap("", 0, 0, 30, 9, UI_INK), 0);
    CHECK_EQ(ui_text_wrap("ends in a space ", 0, 0, 30, 9, UI_INK), 1);
    CHECK_EQ(ui_text_wrap("\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9 \xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", 0, 0, 9, 9, UI_INK), 1);   /* nine characters */
    CHECK_EQ(ui_text_wrap("\xE6\x97\xA5\xE6\x97\xA5\xE6\x97\xA5\xE6\x97\xA5", 0, 0, 3, 9, UI_INK), 2);
    CHECK_EQ(ui_text_wrap("a word and more than fits here", 0, 0, 6, 2, UI_INK), 2);
}

/* a save that fails leaves the old file, and the owner is told */
static void test_failed_save_keeps_the_old_file(void) {
    fresh_data();
    char tmp[256], cmd[600];
    put_data("settings.cfg", "theme = Ocean\nmaster = 4\n");
    snprintf(tmp, sizeof tmp, "%s/settings.cfg.tmp", DATA);   /* a folder in the way of the temporary file: writing fails */
    snprintf(cmd, sizeof cmd, "mkdir '%s'", tmp);
    CHECK(system(cmd) == 0);
    reset_script();
    tap(B(UP)); tap(B(A)); idle(3);          /* Settings */
    tap(B(DOWN)); tap(B(A)); idle(3);        /* Sound */
    tap(B(RIGHT)); tap(B(B)); idle(5);       /* louder, save */
    run_os(false, 0);
    CHECK(os_modal_active());
    char *t = read_data("settings.cfg");
    CHECK(t && !strcmp(t, "theme = Ocean\nmaster = 4\n"));
    free(t);
    CHECK(remove(tmp) == 0);
}

static void test_names_from_other_alphabets(void) {
    char n[OS_NAME_MAX];
    os_name_sanitize("Pok\xC3\xA9mon Caf\xC3\xA9 \xE6\x97\xA5\xE6\x9C\xAC", n, sizeof n);
    CHECK(!strcmp(n, "Pokemon Cafe"));
    os_name_sanitize("Two\nLines", n, sizeof n);
    CHECK(!strcmp(n, "Two Lines"));
    os_name_sanitize("Kipp\xE2\x80\x99s \xC3\x86on \xE2\x80\x94 \xC3\x9F", n, sizeof n);
    CHECK(!strcmp(n, "Kipp's AEon - ss"));
    os_name_sanitize("cut \xC3", n, sizeof n);
    CHECK(!strcmp(n, "cut"));
}

/* software whose file is away for a while comes back to its folder, name and place in the list */
static void test_software_that_comes_back(void) {
    static os_library A, Bl;
    static char buf[64 * 1024];
    os_lib_init_defaults(&A);
    os_item it;
    memset(&it, 0, sizeof it);
    it.builtin = -1;
    snprintf(it.id, sizeof it.id, "a.game");
    snprintf(it.name, sizeof it.name, "A Game");
    int k = os_lib_add_item(&A, &it, "Games");
    int f = os_lib_folder_create(&A, "Evening");
    CHECK(os_lib_item_move(&A, k, f) && os_lib_item_rename(&A, k, "Mine"));
    os_lib_mark_played(&A, k);
    CHECK(os_lib_item_remove(&A, k));
    CHECK_EQ(A.nitems, 0);
    CHECK(os_lib_folder_rename(&A, f, "Night"));
    CHECK(os_lib_folder_delete(&A, 0) == 0);
    int n = os_lib_save(&A, buf, sizeof buf);
    CHECK(n > 0);
    os_lib_init_defaults(&Bl);
    CHECK(os_lib_load(&Bl, buf, (size_t)n));
    CHECK_EQ(Bl.nitems, 0);
    snprintf(it.version, sizeof it.version, "2.0");
    k = os_lib_add_item(&Bl, &it, "Games");
    CHECK(k == 0 && !strcmp(Bl.items[0].name, "Mine") && !strcmp(Bl.items[0].original_name, "A Game"));
    CHECK(!strcmp(Bl.folders[Bl.items[0].folder].name, "Night"));
    CHECK_EQ(Bl.items[0].last_played, 1);
    CHECK_EQ(Bl.naway, 0);
    /* its folder deleted meanwhile: Unsorted */
    os_lib_item_remove(&Bl, 0);
    os_lib_folder_delete(&Bl, os_lib_folder_find(&Bl, "Night"));
    k = os_lib_add_item(&Bl, &it, "Games");
    CHECK_EQ(Bl.items[k].folder, os_lib_folder_unsorted(&Bl));
    /* an updated cartridge: what it says is new, what the owner chose stays */
    snprintf(it.name, sizeof it.name, "A Game II");
    os_lib_item_refresh(&Bl, k, &it);
    CHECK(!strcmp(Bl.items[k].name, "Mine") && !strcmp(Bl.items[k].original_name, "A Game II") && !strcmp(Bl.items[k].version, "2.0"));
    /* only so many are remembered: the oldest goes */
    for (int i = 0; i < OS_MAX_AWAY + 5; i++) {
        snprintf(it.id, sizeof it.id, "x.%d", i);
        os_lib_item_remove(&Bl, os_lib_add_item(&Bl, &it, "Games"));
    }
    CHECK_EQ(Bl.naway, OS_MAX_AWAY);
    snprintf(it.id, sizeof it.id, "x.%d", OS_MAX_AWAY + 4);
    CHECK(!strcmp(Bl.away[OS_MAX_AWAY - 1].id, it.id));
    check_invariants(&Bl);
}

static void test_boot_to_main_and_theme_choice(void) {
    fresh_data();
    reset_script();
    idle(5);                                /* the home screen comes up at once */
    taps(B(DOWN), 2); tap(B(A));            /* SETTINGS */
    taps(B(DOWN), 2); tap(B(A));            /* Theme */
    taps(B(DOWN), 3); tap(B(A));            /* Blueberry (index 3), apply */
    run_os(false, 10);
    CHECK_EQ(os_current_scene(), OS_SCENE_SETTINGS);
    CHECK_EQ(os_settings_get()->theme, 3);
    CHECK_EQ(kb_os_palette_theme(), 3);
    CHECK(strcmp(kb_palette_get()->name, "Blueberry") == 0);
    char *s = read_data("settings.cfg");
    CHECK(s && strstr(s, "theme = Blueberry"));
    free(s);
}

static void test_theme_cancel_reverts(void) {
    reset_script();
    taps(B(DOWN), 2); tap(B(A)); taps(B(DOWN), 2); tap(B(A));
    taps(B(DOWN), 5);
    tap(B(B));                              /* cancel: preview only */
    run_os(false, 5);
    CHECK_EQ(os_settings_get()->theme, 3);  /* still Blueberry from the saved settings */
    CHECK(strcmp(kb_palette_get()->name, "Blueberry") == 0);
}

static bool slurp(const char *name, char *out, size_t cap) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", DATA, name);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    out[fread(out, 1, cap - 1, f)] = '\0';
    fclose(f);
    return true;
}
static void write_data(const char *name, const char *text) {
    char p[256];
    snprintf(p, sizeof p, "%s/%s", DATA, name);
    FILE *f = fopen(p, "wb");
    CHECK(f != NULL);
    if (f) { fputs(text, f); fclose(f); }
}

/* a card with as many games as it can take, without its games folder for once: every one goes back where it was */
static void test_hundreds_come_back(void) {
    static os_library L;
    static char text[256 * 1024];
    os_lib_init_defaults(&L);
    os_item it;
    memset(&it, 0, sizeof it);
    it.builtin = -1;
    int lost = 0;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < 512; i++) {
            snprintf(it.id, sizeof it.id, "dev.somebody-with-a-long-name.their-game-number.%03d", i);
            snprintf(it.name, sizeof it.name, "Game %d", i);
            int k = os_lib_add_item(&L, &it, "Games");
            CHECK(k >= 0);
            char mine[OS_NAME_MAX];
            snprintf(mine, sizeof mine, "My very own name %03d", i);
            if (!pass) { CHECK(os_lib_item_rename(&L, k, mine)); CHECK(os_lib_item_move(&L, k, 1)); }
            else lost += strcmp(L.items[k].name, mine) || L.items[k].folder != 1;
        }
        while (!pass && L.nitems) os_lib_item_remove(&L, L.nitems - 1);
        if (!pass) {   /* and through the file on the card */
            int n = os_lib_save(&L, text, 160 * 1024);   /* the room save_library() has */
            CHECK(n > 0);
            os_lib_init_defaults(&L);
            CHECK(os_lib_load(&L, text, (size_t)n));
        }
    }
    CHECK_EQ(lost, 0);
}

/* one name changed in a palette list longer than 64 KB: the rest of the list stays */
static void test_rename_in_a_long_list(void) {
    size_t cap = 2000 * 60, n = 0;
    char *t = malloc(cap), p[256];
    for (int i = 0; i < 2000; i++) n += (size_t)snprintf(t + n, cap - n, "Pal %04d|#102030 #304050 #607080 #a0b0c0 #f0f0f0\n", i);
    write_data("palettes.txt", t);
    os_config oc = { .data_dir = DATA };
    (void)os_app(&oc);
    static os_own_palette list[OS_OWN_MAX];
    CHECK(os_own_palettes(list, OS_OWN_MAX) > 3);
    CHECK(os_own_rename(&list[3], "Pal ABCD"));
    snprintf(p, sizeof p, "%s/palettes.txt", DATA);
    size_t len = 0;
    char *now = os_file_read(p, cap, &len);
    CHECK_EQ((int)len, (int)n);
    CHECK(now && strstr(now, "\nPal ABCD|#102030") && strstr(now, "\nPal 1999|#102030"));
    free(now);
    free(t);
    remove(p);
}

static uint32_t col(const kb_palette *p, int i) { return kb_rgb_pack(p->colors[i]); }
static int own_find(const os_own_palette *own, int n, const char *name) {
    for (int i = 0; i < n; i++) if (!strcmp(own[i].p.name, name)) return i;
    return -1;
}

/* every kind of palette file, with any number of colours */
static void test_palette_files(void) {
    kb_palette p;
#define READ(t) os_palette_read(t, strlen(t), &p)
    CHECK(READ("102030\r\n405060\r\n708090\r\na0b0c0\r\nd0e0f0"));
    CHECK(col(&p, 0) == 0x102030 && col(&p, 1) == 0x405060 && col(&p, 4) == 0xD0E0F0);
    CHECK(READ("\xEF\xBB\xBF" "102030\n405060\n708090\na0b0c0\nd0e0f0\n") && col(&p, 0) == 0x102030);
    CHECK(READ("GIMP Palette\nName: Night 5\nColumns: 0\n#\n 16  32  48\tdark\n 64 80 96 Untitled\n112 128 144\n160 176 192\n255 255 300\n"));
    CHECK(col(&p, 0) == 0x102030 && col(&p, 3) == 0xA0B0C0 && col(&p, 4) == 0xFFFFFF);
    CHECK(READ("JASC-PAL\r\n0100\r\n5\r\n16 32 48\r\n64 80 96\r\n112 128 144\r\n160 176 192\r\n208 224 240\r\n") && col(&p, 1) == 0x405060 && col(&p, 4) == 0xD0E0F0);
    CHECK(READ("; paint.net Palette File\n;Colors: 5\nFF102030\nFF405060\nFF708090\nFFA0B0C0\nFFD0E0F0\n") && col(&p, 0) == 0x102030 && col(&p, 4) == 0xD0E0F0);
    CHECK(READ("{\"name\":\"facade\",\"colors\":[\"#102030\",\"#405060\",\"#708090\",\"#a0b0c0\",\"#fff\"]}") && col(&p, 0) == 0x102030 && col(&p, 4) == 0xFFFFFF);
    /* eight colours: the darkest, the lightest and three between. Two or one: used more than once */
    CHECK(READ("ffffff\n000000\n202020\n404040\n606060\n808080\na0a0a0\nc0c0c0\n"));
    CHECK(col(&p, 0) == 0 && col(&p, 4) == 0xFFFFFF && col(&p, 1) == 0x404040 && col(&p, 2) == 0x808080 && col(&p, 3) == 0xA0A0A0);
    CHECK(READ("000000\nffffff\n") && col(&p, 0) == 0 && col(&p, 1) == 0 && col(&p, 4) == 0xFFFFFF);
    CHECK(READ("ff8000") && col(&p, 0) == 0xFF8000 && col(&p, 4) == 0xFF8000);
    CHECK(!READ("") && !READ("hello\nworld\n") && !READ("12345\n1234567\n"));
#undef READ
}

/* palettes of one's own as system themes: saved in Palette Studio, or dropped as files. None is refused. */
static void test_own_palettes_as_themes(void) {
    fresh_data();
    reset_script();
    idle(5);
    run_os(false, 0);
    static os_own_palette own[16];
    char p[256];
    snprintf(p, sizeof p, "%s/palettes", DATA);
    kb_platform_mkdirs(p);
    write_data("palettes.txt", "My Palette 1|#ffffff #102030 #804020 #c08040 #406080\nbroken\nGrey fog|#808080 #808080 #808080 #808080 #808080\n");
    write_data("palettes/night-train.hex", "ffe0a0\r\n201010\r\n803030\r\nc06040\r\n401818\r\n");
    write_data("palettes/Six-Pack.hex", "000000\n111111\n222222\n333333\n444444\n555555\n");
    write_data("palettes/._night-train.hex", "junk");
    write_data("palettes/notes.txt", "nothing here");
    write_data("palettes/Caps.HEX", "ff0000");
    CHECK_EQ(os_own_palettes(own, 16), 5);
    snprintf(p, sizeof p, "%s/palettes/Caps.HEX", DATA);
    CHECK(own_find(own, 5, "Caps") >= 0 && remove(p) == 0);
    CHECK_EQ(os_own_palettes(own, 16), 4);
    CHECK(!strcmp(own[0].p.name, "My Palette 1") && !strcmp(own[1].p.name, "Grey fog") && !strcmp(own[2].p.name, "Night train") && !strcmp(own[3].p.name, "Six-Pack"));
    CHECK_EQ(col(&own[0].p, 0), 0x102030);     /* dark to light, as the menus need it */
    CHECK_EQ(col(&own[0].p, 4), 0xFFFFFF);
    CHECK_EQ(col(&own[2].p, 1), 0x401818);
    CHECK_EQ(os_own_palettes(own, 2), 2);
    /* the list starts with them and opens on the current theme: up three times from the first built-in one is Grey fog,
     * five times the same colour. It is taken like any other. */
    reset_script();
    idle(5);
    taps(B(DOWN), 2); tap(B(A)); taps(B(DOWN), 2); tap(B(A));
    taps(B(UP), 3); tap(B(A));
    run_os(false, 5);
    CHECK_EQ(os_current_scene(), OS_SCENE_SETTINGS);
    CHECK(!os_modal_active());
    CHECK(os_settings_get()->own && !strcmp(kb_os_palette()->name, "Grey fog"));
    CHECK_EQ(col(kb_palette_get(), 0), 0x808080);
    CHECK_EQ(col(kb_palette_get(), 4), 0x808080);
    /* it is still there at the next start, even if the palette itself is gone, and stays in the list while in use */
    write_data("palettes.txt", "");
    reset_script();
    idle(5);
    run_os(false, 5);
    CHECK(os_settings_get()->own && !strcmp(kb_palette_get()->name, "Grey fog"));
    reset_script();
    idle(5);
    taps(B(DOWN), 2); tap(B(A)); taps(B(DOWN), 2); tap(B(A));
    tap(B(A));
    run_os(false, 5);
    CHECK(os_settings_get()->own && !strcmp(kb_palette_get()->name, "Grey fog"));
    /* menus that cannot be read: the settings file is deleted on a computer, and the standard look is back */
    CHECK(slurp("settings.cfg", p, sizeof p) && strstr(p, "Delete this file"));
    snprintf(p, sizeof p, "%s/settings.cfg", DATA);
    CHECK_EQ(remove(p), 0);
    reset_script();
    idle(5);
    run_os(false, 5);
    CHECK(!os_settings_get()->own && !strcmp(kb_palette_get()->name, "Kawaii"));
    CHECK_EQ(os_own_palettes(own, 16), 2);     /* the palette files are still there */
    /* or changed: a theme by name, one's own too, whatever the capitals */
    write_data("settings.cfg", "\xEF\xBB\xBFtheme = night TRAIN\r\nmaster = 3\r\n");
    reset_script();
    idle(5);
    run_os(false, 5);
    CHECK(os_settings_get()->own && !strcmp(kb_palette_get()->name, "Night train") && os_settings_get()->master == 3);
    write_data("settings.cfg", "theme = Mint\n");
    reset_script();
    idle(5);
    run_os(false, 5);
    CHECK(!os_settings_get()->own && !strcmp(kb_palette_get()->name, "Mint"));
}

/* other names for them, on the card too */
static void test_rename_own_palettes(void) {
    static os_own_palette own[16];
    write_data("palettes.txt", "My Palette 1|#ffffff #102030 #804020 #c08040 #406080\n# a remark\nMy Palette 2|#808080 #808080 #808080 #808080 #808080\n");
    int n = os_own_palettes(own, 16), i = own_find(own, n, "My Palette 2");
    CHECK_EQ(n, 4);
    CHECK(i >= 0 && os_own_rename(&own[i], "Fog | 5: grey?"));
    CHECK(!strcmp(own[i].p.name, "Fog  5: grey?"));
    char buf[2048];
    CHECK(slurp("palettes.txt", buf, sizeof buf));
    CHECK(!strcmp(buf, "My Palette 1|#ffffff #102030 #804020 #c08040 #406080\n# a remark\nFog  5: grey?|#808080 #808080 #808080 #808080 #808080\n"));
    i = own_find(own, n, "Night train");
    CHECK(i >= 0 && os_own_rename(&own[i], "Orient Express!?"));
    CHECK(!strcmp(own[i].p.name, "Orient Express!"));
    CHECK(slurp("palettes/Orient Express!.hex", buf, sizeof buf) && !slurp("palettes/night-train.hex", buf, sizeof buf));
    CHECK(os_own_rename(&own[i], "orient Express!") && slurp("palettes/orient Express!.hex", buf, sizeof buf));   /* only a capital */
    i = own_find(own, n, "Six-Pack");
    CHECK(i >= 0 && os_own_rename(&own[i], "orient Express!"));     /* taken: a number is added */
    CHECK(!strcmp(own[i].p.name, "orient Express! 2") && slurp("palettes/orient Express! 2.hex", buf, sizeof buf));
    CHECK(!os_own_rename(&own[i], "???") && !strcmp(own[i].p.name, "orient Express! 2"));
    /* on the console: C in the theme list. The one in use keeps being in use, under the new name. */
    write_data("palettes.txt", "Fog|#808080 #818181 #828282 #838383 #848484\n");
    write_data("settings.cfg", "theme = Fog\n");
    reset_script();
    idle(5);
    taps(B(DOWN), 2); tap(B(A)); taps(B(DOWN), 2); tap(B(A));
    tap(B(C));
    taps(B(B), 3);              /* away with F o g */
    taps(B(A), 2);              /* A A */
    tap(B(START));
    idle(5);
    run_os(false, 5);
    CHECK_EQ(os_current_scene(), OS_SCENE_THEME);
    CHECK(slurp("palettes.txt", buf, sizeof buf) && !strncmp(buf, "AA|#808080", 10));
    CHECK(os_settings_get()->own && !strcmp(kb_os_palette()->name, "AA"));
    CHECK(slurp("settings.cfg", buf, sizeof buf) && strstr(buf, "848484 AA"));
    remove("test_os_data/palettes/orient Express!.hex"); remove("test_os_data/palettes/orient Express! 2.hex");
    remove("test_os_data/palettes/._night-train.hex"); remove("test_os_data/palettes/notes.txt"); remove("test_os_data/palettes.txt");
    fresh_data();
}

/* the frame rate in the corner of a running game, and the settings line that switches it on */
static void test_frame_rate_display(void) {
    fresh_data();
    os_settings s, t;
    os_settings_defaults(&s);
    CHECK(!s.show_fps);
    s.show_fps = true;
    char buf[2048];
    int n = os_settings_save(&s, buf, sizeof buf);
    os_settings_defaults(&t);
    os_settings_load(&t, buf, (size_t)n);
    CHECK(t.show_fps);
    reset_script();
    idle(5);
    taps(B(DOWN), 2); tap(B(A)); taps(B(DOWN), 3); tap(B(A));    /* Settings > Display */
    taps(B(DOWN), 3); tap(B(A)); tap(B(B));                       /* Frame rate: on */
    run_os(false, 5);
    CHECK(os_settings_get()->show_fps);
    fresh_data();
}

static void test_launch_and_return_restores_os_palette(void) {
    reset_script();
    tap(B(A));                              /* LIBRARY (root) */
    taps(B(DOWN), 2); tap(B(A));            /* Demos (sorted: Dither Plasma, Palette Lab, ...) */
    tap(B(DOWN)); tap(B(A));                /* launch Palette Lab */
    idle(30);
    hold(B(START) | B(SELECT), OS_HOME_HOLD_FRAMES + 4);
    run_os(false, 10);
    CHECK(P.saw_app);
    CHECK(strcmp(P.app_palette, "Kawaii") == 0);         /* the game used its own palette... */
    CHECK(os_running_app_id() == NULL);
    CHECK_EQ(os_current_scene(), OS_SCENE_FOLDER);
    CHECK(strcmp(kb_palette_get()->name, "Blueberry") == 0);   /* ...and the OS got its theme back */
    const os_library *L = os_library_get();
    int lab = os_lib_item_find(L, "builtin.palette-lab");
    CHECK(L->items[lab].last_played > 0);
    CHECK_EQ(kb_audio_active_voices(), 0);
}

static void test_last_location_remembered(void) {
    reset_script();
    tap(B(A));                              /* should open Demos directly */
    run_os(false, 5);
    CHECK_EQ(os_current_scene(), OS_SCENE_FOLDER);
    const os_library *L = os_library_get();
    CHECK_EQ(L->last_folder, os_lib_folder_find(L, "Demos"));
}

/* Put the library's remembered location where a session should start (as if the user left it there). */
static void set_last(const char *folder, int index) {
    os_library L;
    os_lib_init_defaults(&L);
    os_builtins_register(&L);
    char *t = read_data("library.cfg");
    if (t) { os_lib_load(&L, t, strlen(t)); free(t); }
    L.last_folder = folder ? os_lib_folder_find(&L, folder) : -1;
    L.last_index = index;
    static char buf[16384];
    int n = os_lib_save(&L, buf, sizeof buf);
    char p[256];
    snprintf(p, sizeof p, "%s/library.cfg", DATA);
    CHECK(n > 0 && os_file_write(p, buf, (size_t)n));
}

static void test_keyboard_create_and_delete_folder(void) {
    set_last(NULL, 0);
    reset_script();
    tap(B(A));                              /* library root, cursor on Games */
    taps(B(DOWN), 5);                       /* "New folder" row (after 5 folders) */
    tap(B(A));                              /* keyboard */
    tap(B(A)); tap(B(RIGHT)); tap(B(A));    /* "AB" */
    tap(B(START));
    run_os(false, 5);
    const os_library *L = os_library_get();
    CHECK_EQ(os_lib_folder_find(L, "AB"), 4);   /* inserted before Unsorted */
    CHECK_EQ(L->nfolders, 6);
    char *s = read_data("library.cfg");
    CHECK(s && strstr(s, "folder\t0\tAB"));
    free(s);

    /* move Palette Lab from Demos into AB */
    set_last("Demos", 1);                   /* cursor on Palette Lab */
    reset_script();
    tap(B(A));                              /* Demos */
    tap(B(C));                              /* item menu: Launch, Info, Rename, Move to... */
    taps(B(DOWN), 3); tap(B(A));
    taps(B(DOWN), 3); tap(B(A));            /* Games, Applications, Utilities, AB, Unsorted → AB */
    tap(B(A));                              /* dismiss "Moved to AB." */
    run_os(false, 5);
    L = os_library_get();
    int lab = os_lib_item_find(L, "builtin.palette-lab");
    CHECK(strcmp(L->folders[L->items[lab].folder].name, "AB") == 0);
    int n_items = L->nitems;

    /* delete AB: its software must survive in Unsorted */
    set_last(NULL, 4);
    reset_script();
    tap(B(A));                              /* root, cursor on AB */
    tap(B(C));                              /* Open, Rename, Delete folder, New folder */
    taps(B(DOWN), 2); tap(B(A));
    tap(B(RIGHT)); tap(B(A));               /* YES */
    tap(B(A));                              /* dismiss message */
    run_os(false, 5);
    L = os_library_get();
    CHECK_EQ(os_lib_folder_find(L, "AB"), -1);
    CHECK_EQ(L->nitems, n_items);
    lab = os_lib_item_find(L, "builtin.palette-lab");
    CHECK(L->folders[L->items[lab].folder].system);
    CHECK_EQ(os_lib_folder_find(L, "Games"), 0);    /* nothing else touched */
}

static void test_rename_software_via_keyboard(void) {
    set_last("Games", 4);                   /* Blockfall, Bunker 9, Deep Delve, Mochi Quest, Star Catcher */
    reset_script();
    tap(B(A));                              /* Games */
    tap(B(C)); taps(B(DOWN), 2); tap(B(A)); /* Rename */
    taps(B(B), 12);                         /* delete "Star Catcher" one letter at a time */
    tap(B(DOWN)); tap(B(A));                /* row 1, col 0 = 'K' */
    tap(B(START));
    run_os(false, 5);
    const os_library *L = os_library_get();
    int sc = os_lib_item_find(L, "builtin.star-catcher");
    CHECK(strcmp(L->items[sc].name, "K") == 0);
    CHECK(strcmp(L->items[sc].original_name, "Star Catcher") == 0);
}

static void test_dev_mode_from_about(void) {
    reset_script();
    taps(B(DOWN), 2); tap(B(A));            /* settings */
    taps(B(DOWN), 4); tap(B(A));            /* About (no Device row without a device) */
    hold(B(L) | B(R), 30);                  /* too short */
    idle(4);
    run_os(false, 2);
    CHECK_EQ(os_current_scene(), OS_SCENE_ABOUT);
    reset_script();
    taps(B(DOWN), 2); tap(B(A));
    taps(B(DOWN), 4); tap(B(A));
    hold(B(L) | B(R), OS_DEV_ABOUT_FRAMES + 2);
    idle(4);
    run_os(false, 2);
    CHECK_EQ(os_current_scene(), OS_SCENE_DEV);
}

static void test_controller_tester_and_sound(void) {
    reset_script();
    taps(B(DOWN), 2); tap(B(A));            /* settings */
    tap(B(A));                              /* controller tester */
    idle(4);
    tap(B(A)); tap(B(B)); tap(B(L) | B(R) | B(C));
    hold(B(START) | B(SELECT), OS_HOME_HOLD_FRAMES + 2);
    run_os(false, 5);
    CHECK_EQ(os_current_scene(), OS_SCENE_SETTINGS);

    reset_script();
    taps(B(DOWN), 2); tap(B(A));            /* settings */
    tap(B(DOWN)); tap(B(A));                /* Sound */
    taps(B(LEFT), 3);                       /* master 8 → 5 */
    taps(B(DOWN), 3); tap(B(A));            /* mute on */
    tap(B(B));                              /* save */
    run_os(false, 5);
    CHECK_EQ(os_settings_get()->master, 5);
    CHECK(os_settings_get()->mute);
    char *s = read_data("settings.cfg");
    CHECK(s && strstr(s, "master = 5") && strstr(s, "mute = 1"));
    free(s);
    kb_audio_set_mute(false);
}

static void test_dev_mode_and_cart_screen(void) {
    reset_script();
    hold(B(START) | B(SELECT), OS_DEV_HOLD_FRAMES + 2);   /* held from power-on */
    run_os(false, 2);
    CHECK_EQ(os_current_scene(), OS_SCENE_DEV);
    /* walk every developer page */
    reset_script();
    for (int i = 0; i < 9; i++) {
        if (i == 4) { tap(B(A)); idle(4); hold(B(START) | B(SELECT), OS_HOME_HOLD_FRAMES + 2); }
        else { tap(B(A)); taps(B(RIGHT), 2); idle(5); tap(B(B)); }
        tap(B(DOWN));
    }
    run_os(true, 2);
    CHECK_EQ(os_current_scene(), OS_SCENE_DEV);

    /* SD card screen renders every slot state within five colours */
    for (int st = 0; st < OS_CART_STATE_COUNT; st++) {
        os_cart_info ci;
        memset(&ci, 0, sizeof ci);
        ci.state = (os_cart_state)st;
        snprintf(ci.name, sizeof ci.name, "Test Cart");
        os_set_cart_info(&ci);
        reset_script();
        tap(B(DOWN)); tap(B(A)); idle(20); tap(B(A)); idle(3);
        run_os(false, 2);
        CHECK_EQ(os_current_scene(), OS_SCENE_CART);
    }
    os_set_cart_info(NULL);
}

static void test_dev_benchmark(void) {
    reset_script();
    hold(B(START) | B(SELECT), OS_DEV_HOLD_FRAMES + 2);
    idle(10);
    taps(B(DOWN), 7);                       /* BENCHMARK */
    tap(B(A));
    idle(40);                               /* one title per update */
    run_os(false, 2);
    CHECK_EQ(os_current_scene(), OS_SCENE_DEV);
    int results = 0;
    for (int i = 0; i < kb_log_count(); i++) {
        const char *l = kb_log_line(i);
        if (strstr(l, "benchmark: ") && strstr(l, " ms") && strstr(l, "FPS")) results++;
    }
    CHECK(results >= 6);                     /* the six heavy built-in titles */
    CHECK(strcmp(kb_palette_get()->name, kb_os_palette()->name) == 0);   /* the OS palette is back */
}

static void test_every_theme_renders_the_os(void) {
    /* main menu, library, settings under all 36 themes: always ≤ 5 colours */
    for (int t = 0; t < kb_theme_count(); t++) {
        char buf[128];
        snprintf(buf, sizeof buf, "theme = %s\n", kb_theme_get(t)->name);
        char p[256];
        snprintf(p, sizeof p, "%s/settings.cfg", DATA);
        os_file_write(p, buf, strlen(buf));
        reset_script();
        idle(3); tap(B(DOWN)); tap(B(DOWN)); tap(B(A)); idle(3);
        run_os(false, 2);
        CHECK_EQ(kb_os_palette_theme(), t);
        CHECK_EQ(kbt_frame().unique_opaque <= 5, 1);
    }
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_library_defaults_and_builtins);
    RUN(test_folders_create_rename_delete);
    RUN(test_items_rename_move_sort);
    RUN(test_library_persistence);
    RUN(test_library_load_fuzz);
    RUN(test_settings);
    RUN(test_palette_studio_saves);
    RUN(test_palette_studio_loses_nothing);
    RUN(test_text_is_readable_in_any_theme);
    RUN(test_text_wrap);
    RUN(test_failed_save_keeps_the_old_file);
    RUN(test_names_from_other_alphabets);
    RUN(test_software_that_comes_back);
    RUN(test_hundreds_come_back);
    RUN(test_rename_in_a_long_list);
    RUN(test_boot_to_main_and_theme_choice);
    RUN(test_theme_cancel_reverts);
    RUN(test_launch_and_return_restores_os_palette);
    RUN(test_last_location_remembered);
    RUN(test_keyboard_create_and_delete_folder);
    RUN(test_rename_software_via_keyboard);
    RUN(test_controller_tester_and_sound);
    RUN(test_dev_mode_and_cart_screen);
    RUN(test_dev_benchmark);
    RUN(test_dev_mode_from_about);
    RUN(test_every_theme_renders_the_os);
    RUN(test_palette_files);
    RUN(test_own_palettes_as_themes);
    RUN(test_rename_own_palettes);
    RUN(test_frame_rate_display);
    TEST_MAIN_END();
}

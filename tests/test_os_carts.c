/* Kirabako OS + cartridges: virtual SD card insert / scan / launch with confirmation / removal while
 * running / eject, installed cartridges in the Library, and refusals (unsupported, native off).
 * Scripted controller input on the headless HAL; every frame validated against the five-colour rule. */
#define _DEFAULT_SOURCE
#include "kb_test.h"
#include "os.h"
#include "os_carts.h"

#include <sys/stat.h>
#include <unistd.h>
#include <stdbool.h>
#include "kbt_win.h"

#ifndef KB_SOURCE_DIR
#error "KB_SOURCE_DIR must point at the source tree"
#endif

#define B(x) KB_BTN_MASK(KB_BTN_##x)

static char tmp_root[256], data_dir[300], lantern[400];
static bool deny_native;   /* the system turns native (C) cartridges off (KIRABAKO_ALLOW_NATIVE=0) */

static void mkdirs(const char *p) {
    char b[512];
    snprintf(b, sizeof b, "%s", p);
    for (char *s = b + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(b, 0755); *s = '/'; }
    mkdir(b, 0755);
}
static void puts_(const char *dir, const char *rel, const char *text) {
    char p[512], d[512];
    snprintf(p, sizeof p, "%s/%s", dir, rel);
    snprintf(d, sizeof d, "%s", p);
    *strrchr(d, '/') = 0;
    mkdirs(d);
    FILE *f = fopen(p, "wb");
    if (f) { fputs(text, f); fclose(f); }
}

/* ---- script: buttons per frame, plus card events at given frames ---- */
static kb_buttons S[8000];
static int SN;
typedef struct { int frame; const char *insert; bool remove; const char *rename_from, *rename_to; } card_event;
static card_event EV[8];
static int NEV;
static void reset_script(void) { SN = 0; NEV = 0; }
static void idle(int n) { while (n-- > 0 && SN < 8000) S[SN++] = 0; }
static void tap(kb_buttons m) { if (SN + 4 > 8000) return; S[SN++] = m; S[SN++] = m; S[SN++] = 0; S[SN++] = 0; }
static void hold(kb_buttons m, int n) { while (n-- > 0 && SN < 8000) S[SN++] = m; idle(3); }
static void at_insert(const char *path) { EV[NEV++] = (card_event){ SN, path, false, NULL, NULL }; }
static void at_remove(void) { EV[NEV++] = (card_event){ SN, NULL, true, NULL, NULL }; }
static void at_rename(const char *a, const char *b) { EV[NEV++] = (card_event){ SN, NULL, false, a, b }; }

typedef struct {
    char app_seen[64];
    char app_palette[32];
    os_cart_state state_seen[OS_CART_STATE_COUNT];
    int  frames_in_app;
} probe;
static probe P;
static int F;

static void hook(void *u, kb_hal *hal, kb_hal_input *in) {
    (void)u; (void)hal; (void)in;
    for (int i = 0; i < NEV; i++)
        if (EV[i].frame == F) {
            if (EV[i].insert) os_card_insert(EV[i].insert);
            if (EV[i].remove) os_card_remove();
            if (EV[i].rename_from) CHECK(rename(EV[i].rename_from, EV[i].rename_to) == 0);
        }
    F++;
    const char *id = os_running_app_id();
    if (id) {
        snprintf(P.app_seen, sizeof P.app_seen, "%s", id);
        snprintf(P.app_palette, sizeof P.app_palette, "%s", kb_palette_get()->name);
        P.frames_in_app++;
    }
    P.state_seen[os_cart_info_get()->state] = 1;
    if (getenv("KB_TRACE")) fprintf(stderr, "  f%-4d %-8s slot=%s btn=%03x app=%s\n", F, os_scene_name(os_current_scene()),
                                    os_cart_state_name(os_cart_info_get()->state), in->buttons, id ? id : "-");
}

static void run_os(bool allow_native, int extra) {
    os_config oc = { .data_dir = data_dir, .allow_native = allow_native, .deny_native = deny_native };
    kb_hal *hal = kb_hal_headless();
    kb_hal_headless_script(hal, S, SN);
    kb_config cfg = kb_config_default(hal);
    cfg.max_frames = (uint64_t)(SN + extra);
    cfg.fixed_step_no_sleep = true;
    cfg.validate = KB_VALIDATE_EVERY_FRAME;
    cfg.hooks.host = hook;
    memset(&P, 0, sizeof P);
    F = 0;
    os_card_remove();   /* every run starts with an empty (virtual) slot */
    kb_app app = os_app(&oc);
    CHECK_EQ(kb_run(&app, &cfg), 0);
    const kb_stats *st = kb_get_stats();
    CHECK_EQ(st->validated_frames, st->frame);
    CHECK_EQ(st->failed_frames, 0);
    CHECK_EQ(kb_violations()->total, 0);
    kb_hal_headless_script(hal, NULL, 0);
}

/* ------------------------------------------------------------------ tests */
static void test_insert_launch_and_return(void) {
    reset_script();
    idle(10);
    CHECK(SN == 10);
    at_insert(lantern);
    idle(70);                  /* inserted → scanning → ready */
    tap(B(DOWN)); tap(B(A));   /* SD CARD screen */
    idle(5);
    tap(B(A));                 /* asks first: "Play Lantern Hop?" with YES highlighted */
    idle(5);
    tap(B(A));                 /* yes */
    idle(60);
    tap(B(START));             /* the game's title screen: start */
    idle(60);
    hold(B(START) | B(SELECT), OS_HOME_HOLD_FRAMES + 2);
    run_os(false, 5);
    CHECK(P.state_seen[OS_CART_INSERTED] && P.state_seen[OS_CART_SCANNING] && P.state_seen[OS_CART_VALID]);
    CHECK(strcmp(P.app_seen, "dev.kirabako.lantern-hop") == 0);
    CHECK(strcmp(P.app_palette, "Lantern Hop") == 0);      /* the manifest palette */
    CHECK(P.frames_in_app > 100);
    CHECK_EQ(os_current_scene(), OS_SCENE_CART);           /* back where it was launched from */
    CHECK(os_running_app_id() == NULL);
    CHECK(strcmp(kb_palette_get()->name, kb_os_palette()->name) == 0);
    CHECK_EQ(os_cart_info_get()->state, OS_CART_VALID);
    CHECK(strcmp(os_cart_info_get()->name, "Lantern Hop") == 0);
}

static void test_launch_needs_confirmation(void) {
    reset_script();
    at_insert(lantern);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(A)); idle(5);        /* confirmation open */
    tap(B(B)); idle(20);       /* "no": nothing starts */
    run_os(false, 5);
    CHECK(P.app_seen[0] == '\0');
    CHECK_EQ(os_current_scene(), OS_SCENE_CART);
}

static void test_removed_while_running(void) {
    char card[400], m[500], m2[500];
    snprintf(card, sizeof card, "%s/card_copy.kbx", tmp_root);
    char err[200];
    CHECK(kb_cart_pack(lantern, card, err, sizeof err));
    snprintf(m, sizeof m, "%s", card);
    snprintf(m2, sizeof m2, "%s.pulled", card);
    reset_script();
    at_insert(card);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5); tap(B(A)); idle(5); tap(B(A));
    idle(40);
    at_rename(m, m2);          /* the card is pulled out mid-game */
    idle(80);                  /* no buttons: the software closes by itself and the OS explains why */
    run_os(false, 5);
    CHECK(strcmp(P.app_seen, "dev.kirabako.lantern-hop") == 0);
    CHECK(os_running_app_id() == NULL);
    CHECK_EQ(os_current_scene(), OS_SCENE_CART);
    CHECK(os_modal_active());                              /* "closed because the SD card was removed" */
    CHECK_EQ(os_cart_info_get()->state, OS_CART_NONE);     /* and the slot is empty */
    CHECK(P.frames_in_app < 40 + 30 + 10);                 /* closed within one presence check */

    /* with nothing running, the card can come and go at any time without ejecting */
    rename(m2, m);
    reset_script();
    at_insert(card);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    at_rename(m, m2);          /* pulled while browsing the SD Card screen */
    idle(40);
    at_rename(m2, m);          /* and pushed back in */
    idle(80);
    run_os(false, 2);
    CHECK(P.state_seen[OS_CART_NONE]);
    CHECK(!P.state_seen[OS_CART_READ_ERROR] && !P.state_seen[OS_CART_EJECTED]);
    CHECK_EQ(os_cart_info_get()->state, OS_CART_VALID);
    CHECK(!os_modal_active());
}

/* a cartridge folder with a small manifest; icon = the template's */
static void make_cart(const char *dir, const char *folder, const char *id, const char *name, const char *version, bool icon, const char *lua) {
    char d[600], man[1200];
    snprintf(d, sizeof d, "%s/%s", dir, folder);
    snprintf(man, sizeof man, "{\"kirabako\":1,\"id\":\"%s\",\"name\":\"%s\",\"developer\":\"X\",\"version\":\"%s\",\"type\":\"game\","
             "\"runtime\":\"lua\",\"entry\":\"main.lua\",\"engine\":\"0.1.0\"%s}", id, name, version, icon ? ",\"icon\":\"icon.png\"" : "");
    puts_(d, "manifest.json", man);
    puts_(d, "main.lua", lua);
    if (icon) {
        size_t n;
        char to[700];
        char *png = os_file_read(KB_SOURCE_DIR "/sdk/template/icon.png", 65536, &n);
        snprintf(to, sizeof to, "%s/icon.png", d);
        CHECK(png && os_file_write(to, png, n));
        free(png);
    }
}

/* a card with hundreds of cartridges: all there, in alphabetical order, each with its own icon */
static void test_a_card_with_300_cartridges(void) {
    char many[300];
    snprintf(many, sizeof many, "%s/many", tmp_root);
    for (int i = 0; i < 300; i++) {
        char f[16], id[24], name[24];
        snprintf(f, sizeof f, "c%03d", i);
        snprintf(id, sizeof id, "x.many%d", i);
        snprintf(name, sizeof name, "%s %03d", i % 2 ? "game" : "Game", 299 - i);   /* not the order of the files */
        make_cart(many, f, id, name, "1", i % 10 == 0, "function draw() end");
    }
    os_found_cart *c = calloc(OS_SLOT_MAX_CARTS, sizeof *c);
    int broken = -1, n = os_scan_cartridges(many, c, OS_SLOT_MAX_CARTS, &broken);
    CHECK_EQ(n, 300);
    CHECK_EQ(broken, 0);
    for (int i = 0; i < n; i++) {
        CHECK_EQ(atoi(c[i].info.name + 5), i);
        CHECK_EQ(c[i].has_icon, (299 - i) % 10 == 0);
        for (int r = 0; r < 16; r++) CHECK(c[i].icon[r] == c[i].icon_rows[r]);
    }
    free(c);
    reset_script();
    at_insert(many);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(R)); tap(B(R)); tap(B(L)); tap(B(DOWN)); idle(5);   /* 10 on, 10 on, 10 back, 1 on */
    run_os(false, 2);
    CHECK(!strcmp(os_cart_info_get()->name, "game 011") || !strcmp(os_cart_info_get()->name, "Game 011"));
}

/* two versions of one game next to each other: the newer one is in the Library */
static void test_newer_version_wins(void) {
    CHECK(os_version_cmp("1.10.0", "1.9") > 0);
    CHECK(os_version_cmp("1.0", "1.0.0") == 0);
    CHECK(os_version_cmp("", "1") < 0);
    char games[400];
    snprintf(games, sizeof games, "%s/cartridges", data_dir);
    make_cart(games, "aa-new", "x.twice", "Twice", "1.10", true, "function draw() end");
    make_cart(games, "bb-old", "x.twice", "Twice", "1.9", false, "function draw() end");
    make_cart(games, "cc-builtin", "builtin.blockfall", "Impostor", "9", true, "function draw() end");
    reset_script();
    tap(B(A));
    run_os(false, 2);
    os_library *L = os_library_get();
    int k = os_lib_item_find(L, "x.twice"), b = os_lib_item_find(L, "builtin.blockfall");
    CHECK(k >= 0 && !strcmp(L->items[k].version, "1.10") && L->items[k].icon != NULL);
    CHECK(b >= 0 && L->items[b].builtin >= 0 && !strcmp(L->items[b].name, "Blockfall"));
    char cmd[1300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s/aa-new' '%s/bb-old' '%s/cc-builtin'", games, games, games);
    CHECK(system(cmd) == 0);
}

/* the card goes while the game reads from it: not a program error, but the card */
static void test_pulled_while_reading(void) {
    char card[400], away[400];
    snprintf(card, sizeof card, "%s/reader", tmp_root);
    snprintf(away, sizeof away, "%s/reader-away", tmp_root);
    make_cart(tmp_root, "reader", "x.reader", "Reader", "1", false, "function update() kb.read(\"main.lua\") end\nfunction draw() kb.cls(1) end");
    reset_script();
    at_insert(card);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(A)); idle(5);
    tap(B(A)); idle(40);
    at_rename(card, away);
    idle(20);
    run_os(false, 2);
    CHECK(P.frames_in_app > 30);
    CHECK_EQ(os_current_scene(), OS_SCENE_CART);
    CHECK(os_modal_active());   /* "... because the SD card was removed" */
}

static void test_eject_and_bad_cards(void) {
    reset_script();
    at_insert(lantern);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(SELECT)); idle(10);  /* eject: safe to remove */
    run_os(false, 2);
    CHECK_EQ(os_cart_info_get()->state, OS_CART_EJECTED);
    reset_script();
    at_insert(lantern);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(SELECT)); idle(10);
    at_remove();               /* taken out after ejecting */
    idle(40);
    run_os(false, 2);
    CHECK(P.state_seen[OS_CART_EJECTED]);
    CHECK_EQ(os_cart_info_get()->state, OS_CART_NONE);

    /* a card with nothing Kirabako on it */
    char junk[400];
    snprintf(junk, sizeof junk, "%s/junkcard", tmp_root);
    puts_(junk, "photos/cat.txt", "not a game");
    reset_script();
    at_insert(junk);
    idle(70);
    run_os(false, 2);
    CHECK_EQ(os_cart_info_get()->state, OS_CART_INVALID);

    /* a card with a broken and a too-new cartridge: the too-new one is listed but refuses to start */
    char mixed[400];
    snprintf(mixed, sizeof mixed, "%s/mixedcard", tmp_root);
    puts_(mixed, "BROKEN/manifest.json", "{ not json");
    puts_(mixed, "FUTURE/manifest.json",
          "{\"kirabako\":1,\"id\":\"x.future\",\"name\":\"Future Game\",\"developer\":\"X\",\"version\":\"9\",\"type\":\"game\","
          "\"runtime\":\"lua\",\"entry\":\"main.lua\",\"engine\":\"9.0.0\"}");
    puts_(mixed, "FUTURE/main.lua", "function draw() kb.cls(0) end");
    reset_script();
    at_insert(mixed);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(A)); idle(20);       /* refused with a message: no confirmation, no launch */
    run_os(false, 2);
    CHECK_EQ(os_cart_info_get()->state, OS_CART_VALID);
    CHECK(strcmp(os_cart_info_get()->name, "Future Game") == 0);
    CHECK(strstr(os_cart_info_get()->detail, "9.0.0") != NULL);
    CHECK(P.app_seen[0] == '\0');

    /* native software while the system has native turned off */
    deny_native = true;
    char nat[400];
    snprintf(nat, sizeof nat, "%s/nativecard", tmp_root);
    char man[600];
    snprintf(man, sizeof man,
             "{\"kirabako\":1,\"id\":\"x.native\",\"name\":\"Native Thing\",\"developer\":\"X\",\"version\":\"1\",\"type\":\"app\","
             "\"runtime\":\"native\",\"native\":{\"%s\":\"bin/x.so\"},\"engine\":\"0.1.0\"}", kb_cart_host_arch());
    puts_(nat, "manifest.json", man);
    puts_(nat, "bin/x.so", "not really a library");
    reset_script();
    at_insert(nat);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(A)); idle(20);
    run_os(false, 2);
    CHECK(P.app_seen[0] == '\0');
    CHECK(os_modal_active());   /* the explanation is on screen */
    deny_native = false;
}

static void test_installed_in_library(void) {
    char games[400], kbx[500], err[200];
    snprintf(games, sizeof games, "%s/cartridges", data_dir);
    mkdirs(games);
    snprintf(kbx, sizeof kbx, "%s/lantern-hop.kbx", games);
    CHECK(kb_cart_pack(lantern, kbx, err, sizeof err));
    /* first boot finds it and files it under Games */
    reset_script();
    idle(5);
    run_os(false, 2);
    CHECK_EQ(os_installed_count(), 1);
    os_library *L = os_library_get();
    int k = os_lib_item_find(L, "dev.kirabako.lantern-hop");
    CHECK(k >= 0);
    if (k < 0) return;
    CHECK(L->items[k].builtin < 0 && L->items[k].icon != NULL);
    int games_f = os_lib_folder_find(L, "Games");
    CHECK_EQ(L->items[k].folder, games_f);
    int idx[OS_MAX_ITEMS], n = os_lib_folder_items(L, games_f, idx, OS_MAX_ITEMS), pos = -1;
    for (int i = 0; i < n; i++) if (idx[i] == k) pos = i;
    CHECK(pos >= 0);
    /* second boot: Library → Games → Lantern Hop → confirm → play */
    reset_script();
    tap(B(A)); idle(5);                          /* LIBRARY */
    for (int i = 0; i < games_f; i++) tap(B(DOWN));
    tap(B(A)); idle(5);                          /* Games folder */
    for (int i = 0; i < pos; i++) tap(B(DOWN));
    tap(B(A)); idle(5);                          /* confirm */
    tap(B(A)); idle(60);
    hold(B(START) | B(SELECT), OS_HOME_HOLD_FRAMES + 2);
    run_os(false, 5);
    CHECK(strcmp(P.app_seen, "dev.kirabako.lantern-hop") == 0);
    CHECK_EQ(os_current_scene(), OS_SCENE_FOLDER);
    /* deleting it from the games folder removes it from the Library on the next visit */
    unlink(kbx);
    reset_script();
    tap(B(A)); idle(5);
    run_os(false, 2);
    CHECK_EQ(os_installed_count(), 0);
    CHECK(os_lib_item_find(os_library_get(), "dev.kirabako.lantern-hop") < 0);
}

/* a games folder's autostart.txt starts that cartridge at switch-on (no question); START + SELECT comes back to
 * the menu, and holding START + SELECT at switch-on (developer mode) skips it */
static void test_autostart(void) {
    char games[400], kbx[500], auto_txt[500], err[200];
    snprintf(games, sizeof games, "%s/cartridges", data_dir);
    mkdirs(games);
    snprintf(kbx, sizeof kbx, "%s/lantern-hop.kbx", games);
    CHECK(kb_cart_pack(lantern, kbx, err, sizeof err));
    snprintf(auto_txt, sizeof auto_txt, "%s/autostart.txt", games);
    puts_(games, "autostart.txt", "  dev.kirabako.lantern-hop \r\n(the rest is ignored)\n");
    reset_script();
    idle(40);
    run_os(false, 2);
    CHECK(strcmp(P.app_seen, "dev.kirabako.lantern-hop") == 0);
    CHECK(P.frames_in_app >= 30);
    CHECK_EQ(os_current_scene(), OS_SCENE_APP);
    /* back to the menu with START + SELECT; it is not started again in the same session */
    reset_script();
    idle(20);
    hold(B(START) | B(SELECT), OS_HOME_HOLD_FRAMES + 2);
    idle(30);
    run_os(false, 2);
    CHECK(strcmp(P.app_seen, "dev.kirabako.lantern-hop") == 0);
    CHECK_EQ(os_current_scene(), OS_SCENE_MAIN);
    CHECK(os_running_app_id() == NULL);
    /* developer mode at switch-on skips it */
    reset_script();
    hold(B(START) | B(SELECT), OS_DEV_HOLD_FRAMES + 5);
    idle(20);
    run_os(false, 2);
    CHECK(P.app_seen[0] == '\0');
    CHECK_EQ(os_current_scene(), OS_SCENE_DEV);
    /* an ID nothing has: the console just shows its menu */
    puts_(games, "autostart.txt", "studio.not-here\n");
    reset_script();
    idle(30);
    run_os(false, 2);
    CHECK(P.app_seen[0] == '\0');
    CHECK_EQ(os_current_scene(), OS_SCENE_MAIN);
    unlink(auto_txt);
    unlink(kbx);
}

/* native (C) cartridges run out of the box; developer mode → CARTRIDGES turns them off with one press and back on
 * after a warning; the choice is saved */
static void dev_cart_press_a(void) {
    reset_script();
    hold(B(START) | B(SELECT), OS_DEV_HOLD_FRAMES + 5);
    idle(10);
    for (int i = 0; i < 8; i++) tap(B(DOWN));
    tap(B(A)); idle(5);          /* CARTRIDGES */
    tap(B(A)); idle(5);
}
static void test_native_switch(void) {
    char nat[400], man[600];
    snprintf(nat, sizeof nat, "%s/nativecard2", tmp_root);
    snprintf(man, sizeof man,
             "{\"kirabako\":1,\"id\":\"x.native2\",\"name\":\"Native Two\",\"developer\":\"X\",\"version\":\"1\",\"type\":\"app\","
             "\"runtime\":\"native\",\"native\":{\"%s\":\"bin/x.so\"},\"engine\":\"0.1.0\"}", kb_cart_host_arch());
    puts_(nat, "manifest.json", man);
    puts_(nat, "bin/x.so", "not really a library");
    reset_script();
    idle(5);
    run_os(false, 2);
    CHECK(os_settings_get()->native);          /* on out of the box */
    dev_cart_press_a();
    run_os(false, 2);
    CHECK(!os_settings_get()->native);         /* off with one press */
    /* saved: the next start refuses a C cartridge with the reason, without asking */
    reset_script();
    idle(10);
    at_insert(nat);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(A)); idle(10);
    run_os(false, 2);
    CHECK(!os_settings_get()->native);
    CHECK(P.app_seen[0] == '\0');
    /* on again: the warning opens on NO (still off), then YES */
    dev_cart_press_a();
    tap(B(A)); idle(5);
    run_os(false, 2);
    CHECK(!os_settings_get()->native);
    dev_cart_press_a();
    tap(B(RIGHT)); idle(3);
    tap(B(A)); idle(5);
    run_os(false, 2);
    CHECK(os_settings_get()->native);
    /* and a C cartridge is offered like any other ("Play Native Two?") */
    reset_script();
    idle(10);
    at_insert(nat);
    idle(70);
    tap(B(DOWN)); tap(B(A)); idle(5);
    tap(B(A)); idle(10);
    run_os(false, 2);
    CHECK(os_modal_active());
    /* a system that turns native off wins over the setting */
    deny_native = true;
    dev_cart_press_a();
    run_os(false, 2);
    CHECK(os_settings_get()->native);          /* A does nothing then */
    deny_native = false;
}

#ifdef __linux__
/* A full card (/dev/full takes the place of the file being written): the old save stays, and the player is told on the
 * way home, whatever the game made of kb.save()'s answer. */
static void test_full_card(void) {
    char cart[400], p[700], b[16] = "";
    snprintf(cart, sizeof cart, "%s/saver", tmp_root);
    puts_(cart, "manifest.json", "{\"kirabako\":1,\"id\":\"x.saver\",\"name\":\"Saver\",\"developer\":\"X\",\"version\":\"1\",\"type\":\"game\","
                                 "\"runtime\":\"lua\",\"entry\":\"main.lua\",\"engine\":\"0.1.0\"}");
    puts_(cart, "main.lua", "function update() if kb.btnp('a') then kb.save('new') end end function draw() kb.cls(0) end\n");
    puts_(data_dir, "saves/x.saver.sav", "old");
    snprintf(p, sizeof p, "%s/saves/x.saver.sav.tmp", data_dir);
    for (int full = 1; full >= 0; full--) {
        reset_script();
        idle(10);
        at_insert(cart);
        idle(70);
        tap(B(DOWN)); tap(B(A)); idle(5);
        tap(B(A)); idle(5); tap(B(A)); idle(20);
        tap(B(A)); idle(5);
        hold(B(START) | B(SELECT), OS_HOME_HOLD_FRAMES + 2);
        if (full) CHECK(symlink("/dev/full", p) == 0);
        run_os(false, 5);
        CHECK(strcmp(P.app_seen, "x.saver") == 0);
        CHECK_EQ(os_current_scene(), OS_SCENE_CART);
        CHECK_EQ(os_modal_active(), full);
        snprintf(p, sizeof p, "%s/saves/x.saver.sav", data_dir);
        FILE *f = fopen(p, "rb");
        CHECK(f && fread(b, 1, 3, f) == 3 && !strcmp(b, full ? "old" : "new"));
        if (f) fclose(f);
    }
}
#endif

#ifdef __linux__
/* C software that crashed ended Kirabako with it: at the next start the player is told, software that starts by itself
 * does not start again, and its unpacked files are gone. Not so when the power went. */
static void test_after_a_crash(void) {
    char games[400], kbx[600], err[200], own[300], text[200], p[700], id[64] = "";
    snprintf(own, sizeof own, "%s", data_dir);
    snprintf(data_dir, sizeof data_dir, "%s/crashdata", tmp_root);
    snprintf(games, sizeof games, "%s/cartridges", data_dir);
    mkdirs(games);
    snprintf(kbx, sizeof kbx, "%s/lantern.kbx", games);
    CHECK(kb_cart_pack(lantern, kbx, err, sizeof err));
    puts_(games, "autostart.txt", "dev.kirabako.lantern-hop\n");
    FILE *f = fopen("/proc/sys/kernel/random/boot_id", "r");
    CHECK(f && fscanf(f, "%63s", id) == 1);
    if (f) fclose(f);
    for (int same = 1; same >= 0; same--) {
        snprintf(text, sizeof text, "%s\nSome Game\n", same ? id : "00000000-1111-2222-3333-444444444444");
        puts_(data_dir, "tmp/running", text);
        puts_(data_dir, "tmp/kirabako-native-abcdef/cart.so", "x");
        reset_script();
        idle(120);
        run_os(false, 5);
        CHECK_EQ(P.app_seen[0] == '\0', same);
        CHECK_EQ(os_modal_active(), same);
        snprintf(p, sizeof p, "%s/tmp/running", data_dir);
        CHECK(access(p, F_OK) != 0);
        snprintf(p, sizeof p, "%s/tmp/kirabako-native-abcdef", data_dir);
        CHECK(access(p, F_OK) != 0);
    }
    snprintf(data_dir, sizeof data_dir, "%s", own);
}
#endif

int main(void) {
    snprintf(tmp_root, sizeof tmp_root, "/tmp/kb_os_carts_%d", (int)getpid());
    snprintf(data_dir, sizeof data_dir, "%s/data", tmp_root);
    snprintf(lantern, sizeof lantern, "%s/games/cartridges/lantern-hop", KB_SOURCE_DIR);
    mkdirs(data_dir);
    kb_log_set_stderr(getenv("KB_TRACE") != NULL);
    RUN(test_insert_launch_and_return);
    RUN(test_launch_needs_confirmation);
    RUN(test_removed_while_running);
    RUN(test_pulled_while_reading);
    RUN(test_eject_and_bad_cards);
    RUN(test_a_card_with_300_cartridges);
    RUN(test_newer_version_wins);
    RUN(test_installed_in_library);
    RUN(test_autostart);
    RUN(test_native_switch);
#ifdef __linux__
    RUN(test_full_card);
    RUN(test_after_a_crash);
#endif
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", tmp_root);
    if (system(cmd) != 0) fprintf(stderr, "  (could not remove %s)\n", tmp_root);
    TEST_MAIN_END();
}

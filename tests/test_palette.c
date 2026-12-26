/* Palette manager, themes, cycling, hex import/export, OS palette independence. */
#include "kb_test.h"
#include <math.h>

static const char *const SPEC_THEMES[18] = {
    "Kawaii", "Strawberry", "Watermelon", "Blueberry", "Raspberry", "Peach", "Lemon", "Grape", "Cherry",
    "Kiwi", "Orange", "Coconut", "Dragonfruit", "Plum", "Pineapple", "Mint", "Blackberry", "Melon",
};

static const char *const MOOD_THEMES[18] = {
    "Sakura", "Ocean", "Midnight", "Forest", "Sunset", "Lavender", "Bubblegum", "Pocket", "Paper",
    "Neon", "Arctic", "Ember", "Galaxy", "Mocha", "Desert", "Matcha", "Twilight", "Cotton Candy",
};

static double rgb_dist(kb_rgb a, kb_rgb b) {
    double dr = a.r - b.r, dg = a.g - b.g, db = a.b - b.b;
    return sqrt(dr * dr + dg * dg + db * db);
}

static void test_eighteen_themes_match_spec(void) {
    CHECK_EQ(kb_theme_count(), 36);
    for (int i = 0; i < 18; i++) {
        CHECK(strcmp(kb_theme_get(i)->name, SPEC_THEMES[i]) == 0);
        CHECK_EQ(kb_theme_find(SPEC_THEMES[i]), i);
        CHECK(strcmp(kb_theme_family(i), "Fruit") == 0);
        CHECK(strcmp(kb_theme_get(18 + i)->name, MOOD_THEMES[i]) == 0);
        CHECK_EQ(kb_theme_find(MOOD_THEMES[i]), 18 + i);
        CHECK(strcmp(kb_theme_family(18 + i), "Mood") == 0);
    }
    CHECK_EQ(kb_theme_find("cotton candy"), 35);
    CHECK_EQ(KB_THEME_DEFAULT, 0);
    CHECK(strcmp(kb_theme_get(KB_THEME_DEFAULT)->name, "Kawaii") == 0);
    CHECK_EQ(kb_theme_find("kAwAiI"), 0);
    CHECK_EQ(kb_theme_find("Durian"), -1);
    CHECK(kb_theme_get(36) == NULL && kb_theme_get(-1) == NULL);
}

static void test_themes_are_distinct_and_ordered(void) {
    for (int t = 0; t < kb_theme_count(); t++) {
        const kb_palette *p = kb_theme_get(t);
        kbt_current = p->name;
        CHECK_EQ(kb_palette_unique_count(p), 5);
        for (int i = 0; i < 5; i++)
            for (int j = i + 1; j < 5; j++) CHECK(rgb_dist(p->colors[i], p->colors[j]) >= 48.0);
        /* dark → light: palette order is the default shading ramp */
        for (int i = 0; i < 4; i++) CHECK(kb_rgb_luma(p->colors[i + 1]) - kb_rgb_luma(p->colors[i]) >= 20.0f);
    }
}

static void test_default_palette_is_kawaii(void) {
    CHECK(strcmp(kb_palette_get()->name, "Kawaii") == 0);
    CHECK_EQ(kb_palette_backdrop(), 0);
    uint8_t m[5];
    kb_palette_get_map(m);
    for (int i = 0; i < 5; i++) CHECK_EQ(m[i], i);
}

static void test_set_entry_and_bounds(void) {
    kb_rgb red = { 255, 0, 0 };
    kb_violations_clear();
    kb_palette_set_entry(2, red);
    CHECK_EQ(kb_rgb_pack(kb_palette_entry(2)), 0xFF0000);
    kb_palette_set_entry(5, red);     /* no slot 5 */
    kb_palette_set_entry(-1, red);
    CHECK_EQ(kb_violations()->count[KB_VSRC_PALETTE], 2);
    kb_palette_set_backdrop(7);
    CHECK_EQ(kb_palette_backdrop(), 0);
    CHECK_EQ(kb_violations()->count[KB_VSRC_PALETTE], 3);
    uint8_t bad[5] = { 0, 1, 2, 3, 5 };
    CHECK(!kb_palette_set_map(bad));
    CHECK_EQ(kb_palette_cycle_add(0, 5, 1, 1), -1);
    CHECK_EQ(kb_palette_cycle_add(3, 3, 1, 1), -1);
    CHECK_EQ(kb_palette_cycle_add(0, 4, 0, 1), -1);
}

static void test_rotate_and_cycle_are_permutations(void) {
    kb_palette_rotate(1, 3, 1);
    uint8_t m[5];
    kb_palette_get_map(m);
    CHECK(m[0] == 0 && m[1] == 3 && m[2] == 1 && m[3] == 2 && m[4] == 4);
    kb_palette_rotate(1, 3, -1);
    kb_palette_get_map(m);
    for (int i = 0; i < 5; i++) CHECK_EQ(m[i], i);

    int h = kb_palette_cycle_add(0, 4, 3, 1);
    CHECK(h >= 0);
    for (int f = 0; f < 1000; f++) {
        kb_palette_cycle_tick();
        kb_palette_get_map(m);
        int seen = 0;
        for (int i = 0; i < 5; i++) { CHECK(m[i] < 5); seen |= 1 << m[i]; }
        CHECK_EQ(seen, 0x1F);   /* still a permutation: never a new slot */
    }
    /* 15 frames = 5 steps = full rotation of a 5-slot range */
    kb_palette_cycle_clear();
    kb_palette_map_reset();
    h = kb_palette_cycle_add(0, 4, 3, 1);
    for (int f = 0; f < 15; f++) kb_palette_cycle_tick();
    kb_palette_get_map(m);
    for (int i = 0; i < 5; i++) CHECK_EQ(m[i], i);
    kb_palette_cycle_pause(true);
    kb_palette_cycle_tick(); kb_palette_cycle_tick(); kb_palette_cycle_tick();
    kb_palette_get_map(m);
    for (int i = 0; i < 5; i++) CHECK_EQ(m[i], i);
    kb_palette_cycle_pause(false);
    for (int i = 0; i < KB_MAX_CYCLES; i++) kb_palette_cycle_add(1, 2, 1, 1);
    CHECK_EQ(kb_palette_cycle_add(1, 2, 1, 1), -1);   /* all cycle slots used */
}

static void test_lerp_keeps_five_slots(void) {
    kb_palette out;
    kb_palette_lerp(kb_theme_get(0), kb_theme_get(3), 0.0f, &out);
    for (int i = 0; i < 5; i++) CHECK_EQ(kb_rgb_pack(out.colors[i]), kb_rgb_pack(kb_theme_get(0)->colors[i]));
    kb_palette_lerp(kb_theme_get(0), kb_theme_get(3), 1.0f, &out);
    for (int i = 0; i < 5; i++) CHECK_EQ(kb_rgb_pack(out.colors[i]), kb_rgb_pack(kb_theme_get(3)->colors[i]));
    kb_palette_lerp(kb_theme_get(0), kb_theme_get(3), 7.0f, &out);   /* clamped */
    CHECK_EQ(kb_rgb_pack(out.colors[4]), kb_rgb_pack(kb_theme_get(3)->colors[4]));
}

static void test_nearest(void) {
    const kb_palette *p = kb_theme_get(0);
    for (int i = 0; i < 5; i++) CHECK_EQ(kb_palette_nearest(p, p->colors[i]), i);
    kb_rgb white = { 255, 255, 255 }, black = { 0, 0, 0 };
    CHECK_EQ(kb_palette_nearest(p, white), 4);
    CHECK_EQ(kb_palette_nearest(p, black), 0);
}

static void test_hex_roundtrip_and_rejects(void) {
    char buf[128], err[128];
    for (int t = 0; t < kb_theme_count(); t++) {
        int n = kb_palette_save_hex(kb_theme_get(t), buf, sizeof buf);
        CHECK(n == 35);
        kb_palette p;
        CHECK_EQ(kb_palette_load_hex(buf, (size_t)n, &p, err, sizeof err), 0);
        for (int i = 0; i < 5; i++) CHECK_EQ(kb_rgb_pack(p.colors[i]), kb_rgb_pack(kb_theme_get(t)->colors[i]));
    }
    kb_palette p;
    const char *ok = "; lospec style\n#112233\n445566\r\n\n// comment\n778899\nAABBCC\nddeeff\n";
    CHECK_EQ(kb_palette_load_hex(ok, strlen(ok), &p, err, sizeof err), 0);
    CHECK_EQ(kb_rgb_pack(p.colors[4]), 0xDDEEFF);
    const char *four = "000000\n111111\n222222\n333333\n";
    CHECK_EQ(kb_palette_load_hex(four, strlen(four), &p, err, sizeof err), -1);
    const char *six = "000000\n111111\n222222\n333333\n444444\n555555\n";
    CHECK_EQ(kb_palette_load_hex(six, strlen(six), &p, err, sizeof err), -1);
    CHECK(strstr(err, "five") != NULL);
    const char *junk = "00000G\n111111\n222222\n333333\n444444\n";
    CHECK_EQ(kb_palette_load_hex(junk, strlen(junk), &p, err, sizeof err), -1);
    CHECK_EQ(kb_palette_save_hex(kb_theme_get(0), buf, 10), -1);
}

static void test_os_palette_independent_of_game(void) {
    kb_os_palette_set_theme(kb_theme_find("Mint"));
    kb_palette dungeon = kb_palette_make("Dungeon", 0x000000, 0x404040, 0x808080, 0xC0C0C0, 0xFFFFFF);
    kb_palette_set(&dungeon);                              /* a game picks its own palette */
    CHECK(strcmp(kb_palette_get()->name, "Dungeon") == 0);
    CHECK(strcmp(kb_os_palette()->name, "Mint") == 0);     /* OS theme untouched */
    kb_palette_set(kb_os_palette());                       /* game explicitly asks for the OS palette */
    CHECK(strcmp(kb_palette_get()->name, "Mint") == 0);
    kb_os_palette_set_theme(99);                           /* invalid → default */
    CHECK_EQ(kb_os_palette_theme(), KB_THEME_DEFAULT);
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_eighteen_themes_match_spec);
    RUN(test_themes_are_distinct_and_ordered);
    RUN(test_default_palette_is_kawaii);
    RUN(test_set_entry_and_bounds);
    RUN(test_rotate_and_cycle_are_permutations);
    RUN(test_lerp_keeps_five_slots);
    RUN(test_nearest);
    RUN(test_hex_roundtrip_and_rejects);
    RUN(test_os_palette_independent_of_game);
    TEST_MAIN_END();
}

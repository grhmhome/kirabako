/* Controller state machine, auto-repeat, events, names, key mapping files. */
#include "kb_test.h"

#define M(b) KB_BTN_MASK(KB_BTN_##b)

static void test_press_hold_release(void) {
    kb_input_update(0);
    CHECK(!kb_btn(KB_BTN_A) && !kb_btnp(KB_BTN_A) && !kb_btnr(KB_BTN_A));
    kb_input_update(M(A));
    CHECK(kb_btn(KB_BTN_A) && kb_btnp(KB_BTN_A) && !kb_btnr(KB_BTN_A));
    kb_input_update(M(A));
    CHECK(kb_btn(KB_BTN_A) && !kb_btnp(KB_BTN_A));
    CHECK_EQ(kb_btn_held_frames(KB_BTN_A), 2);
    kb_input_update(0);
    CHECK(!kb_btn(KB_BTN_A) && kb_btnr(KB_BTN_A));
    CHECK_EQ(kb_btn_held_frames(KB_BTN_A), 0);
}

static void test_simultaneous_all_buttons(void) {
    kb_buttons all = M(A) | M(B) | M(C) | M(L) | M(R) | M(START) | M(SELECT) | M(UP) | M(LEFT);
    kb_input_update(all);
    for (int b = 0; b < KB_BTN_COUNT; b++) CHECK_EQ(kb_btn((kb_button)b), (all >> b) & 1);
    int n = 0;
    kb_input_event e;
    while (kb_input_next_event(&e)) { CHECK(e.down); n++; }
    CHECK_EQ(n, 9);
    kb_input_update(0);
    n = 0;
    while (kb_input_next_event(&e)) { CHECK(!e.down); n++; }
    CHECK_EQ(n, 9);
}

static void test_opposite_directions_cancel(void) {
    kb_input_update(M(UP) | M(DOWN) | M(LEFT));
    CHECK(!kb_btn(KB_BTN_UP) && !kb_btn(KB_BTN_DOWN) && kb_btn(KB_BTN_LEFT));
    kb_input_update(M(LEFT) | M(RIGHT));
    CHECK(!kb_btn(KB_BTN_LEFT) && !kb_btn(KB_BTN_RIGHT));
    kb_input_update((kb_buttons)0xFFFF);   /* junk high bits are masked */
    CHECK_EQ(kb_input_state() >> KB_BTN_COUNT, 0);
}

static void test_repeat(void) {
    kb_input_set_repeat(10, 3);
    int fires = 0;
    for (int f = 1; f <= 30; f++) {
        kb_input_update(M(DOWN));
        if (kb_btn_repeat(KB_BTN_DOWN)) fires++;
    }
    /* frame 1, then 11, 14, 17, 20, 23, 26, 29 */
    CHECK_EQ(fires, 8);
    kb_input_set_repeat(18, 5);
}

static void test_names(void) {
    CHECK(strcmp(kb_button_name(KB_BTN_SELECT), "SELECT") == 0);
    CHECK_EQ(kb_button_from_name("start"), KB_BTN_START);
    CHECK_EQ(kb_button_from_name("L"), KB_BTN_L);
    CHECK_EQ(kb_button_from_name("Z"), -1);
    CHECK(!kb_btn((kb_button)42));
}

static void test_keymap(void) {
    kb_keymap_entry e[32];
    int n = kb_keymap_defaults(e, 32);
    CHECK_EQ(n, 11);
    /* spec §5 default table */
    const char *want[KB_BTN_COUNT] = { "Up", "Down", "Left", "Right", "Z", "X", "C", "A", "S", "Return", "Right Shift" };
    for (int i = 0; i < n; i++) CHECK(strcmp(e[i].key, want[e[i].button]) == 0);
    char err[128];
    const char *cfg = "# mine\nA = Space\nB=Left Ctrl\n\nstart = Return\n";
    n = kb_keymap_parse(cfg, strlen(cfg), e, 32, err, sizeof err);
    CHECK_EQ(n, 3);
    CHECK(e[0].button == KB_BTN_A && strcmp(e[0].key, "Space") == 0);
    CHECK(e[1].button == KB_BTN_B && strcmp(e[1].key, "Left Ctrl") == 0);
    CHECK(e[2].button == KB_BTN_START);
    /* format → parse round trip */
    char out[1024];
    int len = kb_keymap_format(e, n, out, sizeof out);
    CHECK(len > 0);
    kb_keymap_entry back[32];
    CHECK_EQ(kb_keymap_parse(out, (size_t)len, back, 32, err, sizeof err), n);
    for (int i = 0; i < n; i++) { CHECK_EQ(back[i].button, e[i].button); CHECK(strcmp(back[i].key, e[i].key) == 0); }
    CHECK_EQ(kb_keymap_format(e, n, out, 10), -1);
    const char *bad = "JUMP=Space\n";
    CHECK_EQ(kb_keymap_parse(bad, strlen(bad), e, 32, err, sizeof err), -1);
    const char *bad2 = "A Space\n";
    CHECK_EQ(kb_keymap_parse(bad2, strlen(bad2), e, 32, err, sizeof err), -1);
}

int main(void) {
    kb_log_set_stderr(false);
    RUN(test_press_hold_release);
    RUN(test_simultaneous_all_buttons);
    RUN(test_opposite_directions_cancel);
    RUN(test_repeat);
    RUN(test_names);
    RUN(test_keymap);
    TEST_MAIN_END();
}

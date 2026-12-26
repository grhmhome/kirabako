/* Minimal test harness for Kirabako (no dependencies). */
#ifndef KB_TEST_H
#define KB_TEST_H

#include "kirabako/kirabako.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int kbt_failures, kbt_checks;
static const char *kbt_current = "";

#define CHECK(cond) do { kbt_checks++; if (!(cond)) { kbt_failures++; \
    fprintf(stderr, "  FAIL %s:%d [%s] %s\n", __FILE__, __LINE__, kbt_current, #cond); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); kbt_checks++; if (_a != _b) { kbt_failures++; \
    fprintf(stderr, "  FAIL %s:%d [%s] %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, kbt_current, #a, #b, _a, _b); } } while (0)

#define RUN(fn) do { kbt_current = #fn; kb_engine_init(); fn(); } while (0)
#define TEST_MAIN_END() do { printf("%s: %d checks, %d failures\n", __FILE__, kbt_checks, kbt_failures); \
    return kbt_failures ? 1 : 0; } while (0)

/* Resolve the screen and validate it; returns the report. */
static uint32_t kbt_argb[KB_SCREEN_W * KB_SCREEN_H];
static inline kb_frame_report kbt_frame(void) {
    kb_frame_report r;
    kb_resolve_argb(kb_screen(), kbt_argb);
    kb_validate_frame(kb_screen(), kbt_argb, &r);
    return r;
}

/* Deterministic PRNG (xorshift32). */
static uint32_t kbt_seed = 0x6b617761u;
static inline uint32_t kbt_rand(void) { kbt_seed ^= kbt_seed << 13; kbt_seed ^= kbt_seed >> 17; kbt_seed ^= kbt_seed << 5; return kbt_seed; }
static inline int kbt_range(int lo, int hi) { return lo + (int)(kbt_rand() % (uint32_t)(hi - lo + 1)); }

static inline int kbt_count_index(kb_color c) {
    int n = 0;
    for (int i = 0; i < KB_SCREEN_W * KB_SCREEN_H; i++) n += kb_screen()->pixels[i] == c;
    return n;
}

#endif

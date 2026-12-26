/* Deterministic maths: accuracy against the C library, special cases, and a golden checksum of the exact bits
 * for 200,000 inputs. The checksum was produced on Linux x86_64; the same value on macOS arm64 and Linux arm64
 * proves the results are bit-identical across platforms. */
#include "kb_test.h"
#include "kirabako/kb_math.h"

#include <float.h>
#include <math.h>

static double ulps(double a, double b) {
    if (a == b || (isnan(a) && isnan(b))) return 0;
    if (!isfinite(a) || !isfinite(b)) return 1e30;
    double u = nextafter(fabs(b), INFINITY) - fabs(b);
    if (u < DBL_MIN) u = DBL_MIN;
    return fabs(a - b) / u;
}

static uint64_t bits(double d) { uint64_t u; memcpy(&u, &d, 8); return u; }

static void test_accuracy(void) {
    double w[10] = { 0 };
    for (int i = 0; i < 300000; i++) {
        double r = (double)(kbt_rand() % 1000000001u) / 1e9;   /* [0, 1] */
        double r2 = (double)(kbt_rand() % 1000000001u) / 1e9;
        double x = (r * 2 - 1) * (i % 3 == 0 ? 10.0 : i % 3 == 1 ? 1000.0 : 1e5);
        double u;
        if ((u = ulps(kb_sin(x), sin(x))) > w[0]) w[0] = u;
        if ((u = ulps(kb_cos(x), cos(x))) > w[1]) w[1] = u;
        if (fabs(cos(x)) > 1e-3 && (u = ulps(kb_tan(x), tan(x))) > w[2]) w[2] = u;
        if ((u = ulps(kb_atan(x), atan(x))) > w[3]) w[3] = u;
        double y = (r2 * 2 - 1) * 100;
        if ((u = ulps(kb_atan2(y, x), atan2(y, x))) > w[4]) w[4] = u;
        double e = (r * 2 - 1) * 700;
        if ((u = ulps(kb_exp(e), exp(e))) > w[5]) w[5] = u;
        double l = exp((r2 * 2 - 1) * 700);
        if ((u = ulps(kb_ln(l), log(l))) > w[6]) w[6] = u;
        double b = r * 50, p = (r2 * 2 - 1) * 8;
        if ((u = ulps(kb_pow(b, p), pow(b, p))) > w[7]) w[7] = u;
        double s = r * 2 - 1;
        if ((u = ulps(kb_asin(s), asin(s))) > w[8]) w[8] = u;
        if ((u = ulps(kb_acos(s), acos(s))) > w[9]) w[9] = u;
    }
    static const char *names[10] = { "sin", "cos", "tan", "atan", "atan2", "exp", "ln", "pow", "asin", "acos" };
    static const double limit[10] = { 4, 4, 8, 8, 8, 4, 4, 128, 8, 8 };   /* in units in the last place */
    for (int i = 0; i < 10; i++) {
#ifdef _WIN32
        if (i < 2) continue;   /* the C library's own sin and cos (x87) are far off near multiples of pi: ours are the better ones */
#endif
        if (w[i] > limit[i]) fprintf(stderr, "  %s: %.1f ulp\n", names[i], w[i]);
        CHECK(w[i] <= limit[i]);
    }
    /* float versions agree with the C library to within float rounding */
    for (int i = 0; i < 20000; i++) {
        float x = ((float)(kbt_rand() % 2000001u) / 1e6f - 1.0f) * 50.0f;
        CHECK(fabsf(kb_sinf(x) - sinf(x)) <= 2e-7f);
        CHECK(fabsf(kb_cosf(x) - cosf(x)) <= 2e-7f);
    }
}

static void test_special(void) {
    CHECK(kb_sin(0.0) == 0.0 && kb_cos(0.0) == 1.0);
    CHECK(isnan(kb_sin(INFINITY)) && isnan(kb_cos(NAN)) && isnan(kb_tan(-INFINITY)));
    CHECK(kb_atan(INFINITY) == KB_PI / 2 && kb_atan(-INFINITY) == -KB_PI / 2);
    CHECK(kb_atan2(0.0, -1.0) == KB_PI && kb_atan2(-0.0, -1.0) == -KB_PI);
    CHECK(kb_atan2(1.0, 0.0) == KB_PI / 2 && kb_atan2(-1.0, 0.0) == -KB_PI / 2);
    CHECK(kb_atan2(0.0, 0.0) == 0.0);
    CHECK(fabs(kb_atan2(INFINITY, -INFINITY) - 3 * KB_PI / 4) < 1e-15);
    CHECK(isnan(kb_asin(1.5)) && isnan(kb_acos(-1.0001)));
    CHECK(kb_asin(1.0) == KB_PI / 2 && kb_acos(1.0) == 0.0);
    CHECK(kb_exp(0.0) == 1.0 && kb_exp(1000) == INFINITY && kb_exp(-1000) == 0.0 && isnan(kb_exp(NAN)));
    CHECK(kb_exp(-740) > 0 && kb_exp(-740) < 1e-300);   /* subnormal results */
    CHECK(kb_ln(1.0) == 0.0 && kb_ln(0.0) == -INFINITY && isnan(kb_ln(-1.0)) && kb_ln(INFINITY) == INFINITY);
    CHECK(kb_log2(1024.0) == 10.0 && kb_log2(0.125) == -3.0);
    CHECK(kb_log10(1000.0) == 3.0 && kb_log10(1e22) == 22.0 && kb_log10(1.0) == 0.0);
    CHECK(kb_pow(2, 10) == 1024 && kb_pow(-2, 3) == -8 && kb_pow(10, -2) == 0.01 && kb_pow(3, 0) == 1);
    CHECK(kb_pow(2, 0.5) == sqrt(2.0) && kb_pow(0, 3) == 0 && kb_pow(0, -1) == INFINITY);
    CHECK(isnan(kb_pow(-2, 0.5)) && kb_pow(-8, 1.0 / 3.0) != kb_pow(-8, 1.0 / 3.0));   /* NaN */
    CHECK(kb_pow(0.5, INFINITY) == 0 && kb_pow(2, INFINITY) == INFINITY && kb_pow(-1, INFINITY) == 1);
    CHECK(kb_pow(1, NAN) == 1 && kb_pow(NAN, 0) == 1);
    double s, c;
    kb_sincos(KB_PI / 6, &s, &c);
    CHECK(fabs(s - 0.5) < 1e-15 && fabs(c - sqrt(3.0) / 2) < 1e-15);
}

/* FNV-1a over the exact bits of many results. Change only if the algorithms change on purpose. */
#define GOLDEN_MATH 0x30ab8147da0e17bbull

static void test_golden_bits(void) {
    uint64_t h = 1469598103934665603ull;
    uint32_t seed = 12345;
    for (int i = 0; i < 200000; i++) {
        seed = seed * 1664525u + 1013904223u;
        double r = (double)(seed >> 8) / 16777216.0;   /* exact: 24-bit fraction */
        double x = (r - 0.5) * (i % 4 == 0 ? 20.0 : i % 4 == 1 ? 2000.0 : i % 4 == 2 ? 2e6 : 4.0);
        double v[9] = { kb_sin(x), kb_cos(x), kb_tan(x), kb_atan(x), kb_atan2(x, r - 0.3), kb_exp(x * 0.01),
                        kb_ln(fabs(x) + 1e-3), kb_pow(fabs(x) * 0.01 + 0.5, r * 6 - 3), kb_asin(r * 2 - 1) };
        for (int k = 0; k < 9; k++) {
            uint64_t b = bits(v[k]);
            if (isnan(v[k])) b = 0x7ff8000000000000ull;
            for (int j = 0; j < 8; j++) { h ^= (b >> (j * 8)) & 0xFF; h *= 1099511628211ull; }
        }
    }
    if (h != GOLDEN_MATH) fprintf(stderr, "  math golden: got 0x%016llxull\n", (unsigned long long)h);
    CHECK(h == GOLDEN_MATH);
}

int main(void) {
    RUN(test_accuracy);
    RUN(test_special);
    RUN(test_golden_bits);
    TEST_MAIN_END();
}

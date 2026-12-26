/* Kirabako — deterministic maths (see kb_math.h). Original implementation: Cody–Waite argument reduction and
 * Taylor series evaluated far enough that truncation is below double precision, using only operations IEEE 754
 * rounds exactly. Build with -ffp-contract=off (the project does) so no fused multiply-adds change the bits. */
#include "kirabako/kb_math.h"

#include <math.h>
#include <stdbool.h>

/* π/2 split into three parts: HI and MID have their low bits zero, so n*HI and n*MID are exact for n < 2^20 */
static const double PIO2_HI = 1.5707963267341256;
static const double PIO2_MID = 6.077100506303966e-11;
static const double PIO2_LO = 2.0222662487959506e-21;
static const double TWO_OVER_PI = 0.6366197723675814;
static const double PI_D = 3.141592653589793;
static const double PIO2_D = 1.5707963267948966;
static const double PIO4_D = 0.7853981633974483;
static const double TWO_PI_D = 6.283185307179586;
static const double LN2_HI = 0.6931471805592082;   /* low bits zero: k*LN2_HI exact for |k| < 2^12 */
static const double LN2_LO = 7.371002565167799e-13;
static const double INV_LN2 = 1.4426950408889634;
static const double INV_LN10 = 0.4342944819032518;

/* sin and cos on [-π/4, π/4] (a little beyond is fine): Taylor to x^17 / x^18 */
static double ksin(double x) {
    double z = x * x;
    double p = 1.0 / 355687428096000.0;          /*  1/17! */
    p = p * z - 1.0 / 1307674368000.0;           /* -1/15! */
    p = p * z + 1.0 / 6227020800.0;              /*  1/13! */
    p = p * z - 1.0 / 39916800.0;                /* -1/11! */
    p = p * z + 1.0 / 362880.0;                  /*  1/9!  */
    p = p * z - 1.0 / 5040.0;                    /* -1/7!  */
    p = p * z + 1.0 / 120.0;                     /*  1/5!  */
    p = p * z - 1.0 / 6.0;                       /* -1/3!  */
    return x + x * z * p;
}

static double kcos(double x) {
    double z = x * x;
    double p = 1.0 / 6402373705728000.0;         /*  1/18! */
    p = p * z - 1.0 / 20922789888000.0;          /* -1/16! */
    p = p * z + 1.0 / 87178291200.0;             /*  1/14! */
    p = p * z - 1.0 / 479001600.0;               /* -1/12! */
    p = p * z + 1.0 / 3628800.0;                 /*  1/10! */
    p = p * z - 1.0 / 40320.0;                   /* -1/8!  */
    p = p * z + 1.0 / 720.0;                     /*  1/6!  */
    p = p * z - 1.0 / 24.0;                      /* -1/4!  */
    p = p * z + 0.5;
    return 1.0 - z * p;
}

/* x = n·π/2 + r with |r| <= π/4 (approximately); returns n mod 4 */
static int reduce(double x, double *r) {
    if (x > 1e6 || x < -1e6) x = fmod(x, TWO_PI_D);   /* fmod is exact; accuracy (not determinism) drops here */
    double n = floor(x * TWO_OVER_PI + 0.5);
    *r = ((x - n * PIO2_HI) - n * PIO2_MID) - n * PIO2_LO;
    double q = fmod(n, 4.0);
    if (q < 0) q += 4.0;
    return (int)q;
}

void kb_sincos(double x, double *s, double *c) {
    if (!isfinite(x)) { *s = *c = NAN; return; }
    double r;
    int q = reduce(x, &r);
    double sr = ksin(r), cr = kcos(r);
    switch (q) {
    case 0: *s = sr; *c = cr; break;
    case 1: *s = cr; *c = -sr; break;
    case 2: *s = -sr; *c = -cr; break;
    default: *s = -cr; *c = sr; break;
    }
}

double kb_sin(double x) { double s, c; kb_sincos(x, &s, &c); return s; }
double kb_cos(double x) { double s, c; kb_sincos(x, &s, &c); return c; }
double kb_tan(double x) { double s, c; kb_sincos(x, &s, &c); return s / c; }

/* atan for |x| <= 1: two argument halvings (atan x = 2 atan(x / (1 + sqrt(1 + x²)))) bring |x| below
 * tan(π/16) ≈ 0.199, where the series to x^25 is below double precision. */
static double katan(double x) {
    for (int i = 0; i < 2; i++) x = x / (1.0 + sqrt(1.0 + x * x));
    double z = x * x;
    double p = 1.0 / 25.0;
    p = p * z - 1.0 / 23.0;
    p = p * z + 1.0 / 21.0;
    p = p * z - 1.0 / 19.0;
    p = p * z + 1.0 / 17.0;
    p = p * z - 1.0 / 15.0;
    p = p * z + 1.0 / 13.0;
    p = p * z - 1.0 / 11.0;
    p = p * z + 1.0 / 9.0;
    p = p * z - 1.0 / 7.0;
    p = p * z + 1.0 / 5.0;
    p = p * z - 1.0 / 3.0;
    return 4.0 * (x + x * z * p);
}

double kb_atan(double x) {
    if (isnan(x)) return x;
    if (isinf(x)) return x > 0 ? PIO2_D : -PIO2_D;
    double a = x < 0 ? -x : x, r;
    if (a <= 1.0) r = katan(a);
    else r = PIO2_D - katan(1.0 / a);
    return x < 0 ? -r : r;
}

double kb_atan2(double y, double x) {
    if (isnan(x) || isnan(y)) return NAN;
    if (x == 0.0) {
        if (y == 0.0) return signbit(x) ? (signbit(y) ? -PI_D : PI_D) : y;   /* matches C's atan2 for ±0 */
        return y > 0 ? PIO2_D : -PIO2_D;
    }
    if (isinf(x) || isinf(y)) {
        if (isinf(x) && isinf(y)) {
            double a = x > 0 ? PIO4_D : 3.0 * PIO4_D;
            return y > 0 ? a : -a;
        }
        if (isinf(y)) return y > 0 ? PIO2_D : -PIO2_D;
        return x > 0 ? (signbit(y) ? -0.0 : 0.0) : (signbit(y) ? -PI_D : PI_D);
    }
    double ax = x < 0 ? -x : x, ay = y < 0 ? -y : y, r;
    if (ay <= ax) r = kb_atan(ay / ax);
    else r = PIO2_D - kb_atan(ax / ay);
    if (x < 0) r = PI_D - r;
    return signbit(y) ? -r : r;
}

double kb_asin(double x) {
    if (!(x >= -1.0 && x <= 1.0)) return NAN;
    return kb_atan2(x, sqrt((1.0 - x) * (1.0 + x)));
}

double kb_acos(double x) {
    if (!(x >= -1.0 && x <= 1.0)) return NAN;
    return kb_atan2(sqrt((1.0 - x) * (1.0 + x)), x);
}

double kb_exp(double x) {
    if (isnan(x)) return x;
    if (x > 709.782712893384) return INFINITY;
    if (x < -745.1332191019412) return 0.0;
    double k = floor(x * INV_LN2 + 0.5);
    double r = (x - k * LN2_HI) - k * LN2_LO;    /* |r| <= ln2/2 */
    double p = 1.0 / 20922789888000.0;           /* 1/16!: series to r^16 */
    p = p * r + 1.0 / 1307674368000.0;
    p = p * r + 1.0 / 87178291200.0;
    p = p * r + 1.0 / 6227020800.0;
    p = p * r + 1.0 / 479001600.0;
    p = p * r + 1.0 / 39916800.0;
    p = p * r + 1.0 / 3628800.0;
    p = p * r + 1.0 / 362880.0;
    p = p * r + 1.0 / 40320.0;
    p = p * r + 1.0 / 5040.0;
    p = p * r + 1.0 / 720.0;
    p = p * r + 1.0 / 120.0;
    p = p * r + 1.0 / 24.0;
    p = p * r + 1.0 / 6.0;
    p = p * r + 0.5;
    p = 1.0 + r + r * r * p;
    return ldexp(p, (int)k);
}

double kb_ln(double x) {
    if (isnan(x) || x < 0) return NAN;
    if (x == 0) return -INFINITY;
    if (isinf(x)) return x;
    int e;
    double m = frexp(x, &e);                     /* m in [0.5, 1) */
    if (m < 0.70710678118654752) { m *= 2.0; e--; }
    double s = (m - 1.0) / (m + 1.0), z = s * s; /* |s| <= 0.1716: series to s^21 */
    double p = 1.0 / 21.0;
    p = p * z + 1.0 / 19.0;
    p = p * z + 1.0 / 17.0;
    p = p * z + 1.0 / 15.0;
    p = p * z + 1.0 / 13.0;
    p = p * z + 1.0 / 11.0;
    p = p * z + 1.0 / 9.0;
    p = p * z + 1.0 / 7.0;
    p = p * z + 1.0 / 5.0;
    p = p * z + 1.0 / 3.0;
    double lm = 2.0 * s + 2.0 * s * z * p;
    return (double)e * LN2_HI + (lm + (double)e * LN2_LO);
}

double kb_log2(double x) {
    if (x > 0 && isfinite(x)) {
        int e;
        double m = frexp(x, &e);
        if (m == 0.5) return (double)(e - 1);    /* exact for powers of two */
    }
    return kb_ln(x) * INV_LN2;
}

double kb_log10(double x) {
    double r = kb_ln(x) * INV_LN10;
    if (x > 0 && isfinite(r)) {                  /* exact for powers of ten that doubles hold exactly */
        double k = floor(r + 0.5);
        if (k >= 0 && k <= 22 && fabs(r - k) < 1e-9) {
            double p = 1.0;
            for (int i = 0; i < (int)k; i++) p *= 10.0;
            if (p == x) return k;
        }
    }
    return r;
}

static double ipow(double x, int n) {
    bool neg = n < 0;
    unsigned u = neg ? (unsigned)(-n) : (unsigned)n;
    double r = 1.0, b = x;
    while (u) {
        if (u & 1u) r *= b;
        u >>= 1;
        if (u) b *= b;
    }
    return neg ? 1.0 / r : r;
}

double kb_pow(double x, double y) {
    if (y == 0.0 || x == 1.0) return 1.0;
    if (isnan(x) || isnan(y)) return NAN;
    bool yint = isfinite(y) && floor(y) == y;
    if (yint && fabs(y) <= 64.0) return ipow(x, (int)y);
    if (y == 0.5 && x >= 0 && isfinite(x)) return sqrt(x);   /* exactly rounded */
    if (isinf(y)) {
        double ax = fabs(x);
        if (ax == 1.0) return 1.0;
        return (ax > 1.0) == (y > 0) ? INFINITY : 0.0;
    }
    double sign = 1.0;
    if (x < 0 || (x == 0 && signbit(x))) {
        if (!yint) return x == 0 ? (y > 0 ? 0.0 : INFINITY) : NAN;
        if (fmod(fabs(y), 2.0) == 1.0) sign = -1.0;
        x = -x;
    }
    if (x == 0) return y > 0 ? sign * 0.0 : sign * INFINITY;
    if (isinf(x)) return y > 0 ? sign * INFINITY : sign * 0.0;
    return sign * kb_exp(y * kb_ln(x));
}

float kb_sinf(float x) { return (float)kb_sin((double)x); }
float kb_cosf(float x) { return (float)kb_cos((double)x); }
float kb_tanf(float x) { return (float)kb_tan((double)x); }
float kb_atan2f(float y, float x) { return (float)kb_atan2((double)y, (double)x); }

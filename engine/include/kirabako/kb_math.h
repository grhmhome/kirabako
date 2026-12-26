/* Kirabako — deterministic maths.
 *
 * The C library's sin, cos, exp, pow... are allowed to differ in the last bit between platforms (macOS and
 * glibc do), which would make a rotated sprite or a 3D frame differ by a pixel between the simulator and a
 * handheld. These functions are built only from +, -, *, /, sqrt, floor, fmod, frexp and ldexp, which IEEE 754
 * requires to be exactly rounded, so with -ffp-contract=off they give bit-identical results everywhere.
 *
 * Accuracy: within a few units in the last place of double for normal arguments (sin/cos lose accuracy, not
 * determinism, for |x| above about 1e9). The float versions round the double result. */
#ifndef KIRABAKO_KB_MATH_H
#define KIRABAKO_KB_MATH_H

#ifdef __cplusplus
extern "C" {
#endif

#define KB_PI   3.14159265358979323846
#define KB_PI_F 3.14159265f
#define KB_TAU_F 6.28318531f

double kb_sin(double x);
double kb_cos(double x);
void   kb_sincos(double x, double *s, double *c);
double kb_tan(double x);
double kb_atan(double x);
double kb_atan2(double y, double x);
double kb_asin(double x);
double kb_acos(double x);
double kb_exp(double x);
double kb_ln(double x);         /* natural log; log(0) = -inf, negative → NaN */
double kb_log2(double x);
double kb_log10(double x);
double kb_pow(double x, double y);   /* integer exponents up to ±64 by repeated squaring (exact when representable) */

float kb_sinf(float x);
float kb_cosf(float x);
float kb_tanf(float x);
float kb_atan2f(float y, float x);

#ifdef __cplusplus
}
#endif
#endif

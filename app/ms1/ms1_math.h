/* MS-1 synth core: libm-free math.  Branch-light and safe to run from SRAM during Flash programming (no libc/libm calls, no tables in Flash).
 * The _i functions are inline; exp2f, log2f, powf and sinf also exist once as real functions (ms1_synth.c, in SRAM) for the many places that are not per sample. */
#ifndef MS1_MATH_H
#define MS1_MATH_H
#include <stdint.h>
#include "ms1_config.h"

#define MS1_PI 3.14159265358979f

static MS1_INLINE float ms1_absf(float x) { return x < 0.f ? -x : x; }
static MS1_INLINE float ms1_minf(float a, float b) { return a < b ? a : b; }
static MS1_INLINE float ms1_maxf(float a, float b) { return a > b ? a : b; }
static MS1_INLINE float ms1_clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }

/* 2^x, |relative error| < 1e-6 for x in [-100, 100]. */
static MS1_INLINE float ms1_exp2f_i(float x) {
  union { float f; uint32_t u; } c;
  x = ms1_clampf(x, -100.f, 100.f);
  int32_t i = (int32_t)x; if ((float)i > x) i--;          /* floor */
  float f = x - (float)i;
  float p = 1.f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * (0.00133336f + f * (0.00015404f + f * 0.0000152527f))))));
  c.u = (uint32_t)(i + 127) << 23;                          /* 2^i */
  return p * c.f;
}
/* log2(x) for x > 0, abs error < 5e-6. */
static MS1_INLINE float ms1_log2f_i(float x) {
  union { float f; uint32_t u; } c; c.f = x;
  int32_t e = (int32_t)((c.u >> 23) & 255u) - 127;
  c.u = (c.u & 0x007FFFFFu) | 0x3F800000u;                 /* mantissa in [1,2) */
  float t = (c.f - 1.f) / (c.f + 1.f), t2 = t * t;
  float s = t * (1.f + t2 * (0.33333333f + t2 * (0.2f + t2 * (0.14285714f + t2 * 0.11111111f))));
  return (float)e + s * 2.8853900817f;                      /* 2/ln2 */
}
static MS1_INLINE float ms1_powf_i(float x, float y) { return x <= 0.f ? 0.f : ms1_exp2f_i(y * ms1_log2f_i(x)); }
/* sin(x), abs error ~1e-6, any |x| up to ~1e4. */
static MS1_INLINE float ms1_sinf_i(float x) {
  x -= 6.28318531f * (float)(int32_t)(x * 0.159154943f + (x < 0.f ? -0.5f : 0.5f));   /* to [-pi, pi] */
  if (x > 1.57079633f) x = 3.14159265f - x; else if (x < -1.57079633f) x = -3.14159265f - x;
  float x2 = x * x;
  return x * (1.f + x2 * (-0.16666667f + x2 * (0.00833333f + x2 * (-0.000198413f + x2 * (2.7557e-6f + x2 * -2.505e-8f)))));
}
/* The functions above are inlined where they are used per sample (ms1_*_i).  Everywhere else the out-of-line copies are called: the same code once
 * instead of about fifty times, defined in ms1_synth.c. */
float ms1_exp2f(float x);
float ms1_log2f(float x);
float ms1_powf(float x, float y);
float ms1_sinf(float x);
static MS1_INLINE float ms1_expf(float x) { return ms1_exp2f(x * 1.44269504f); }
static MS1_INLINE float ms1_cosf(float x) { return ms1_sinf(x + 1.57079633f); }
/* tan(x) for x in (0, ~1.5): ratio of two sines. */
static MS1_INLINE float ms1_tanf(float x) { return ms1_sinf(x) / ms1_sinf(1.57079633f - x); }
static MS1_INLINE float ms1_tanhf(float x) {              /* soft clip, rational approx */
  if (x > 3.f) return 1.f;
  if (x < -3.f) return -1.f;
  float x2 = x * x; return x * (27.f + x2) / (27.f + 9.f * x2);
}
#endif

#include "ms1_fcurve.h"
#include "ms1_math.h"
#include "ms1_size.h"
MS1_SZ float fcurve_cut_hz(float c) {
  static const float kc[10] = {0, 16, 32, 48, 64, 80, 96, 112, 120, 127};
  static const float kh[10] = {70.f, 168.f, 405.f, 1043.f, 2625.f, 6080.f, 11700.f, 17500.f, 20000.f, 22000.f};
  int i = 0; while (i < 8 && c >= kc[i + 1]) i++;
  float t = (c - kc[i]) / (kc[i + 1] - kc[i]); if (t < 0.f) t = 0.f;
  return kh[i] * ms1_powf(kh[i + 1] / kh[i], t);
}
static float log10f_(float x) { return ms1_log2f(x) * 0.30103f; }
MS1_SZ float fcurve_db(int type, float fc, float res, float f) {
  const float w = f / fc, r = res * (1.f / 127.f);
  float p;   /* |H|^2 */
  if (type == 0) {                                   /* four poles with feedback k (self-oscillation at k = 4) */
    const float k = 3.9f * r * r;
    float re = 1.f, im = 0.f;                          /* (1 + jw)^4 */
    for (int i = 0; i < 4; i++) { const float nr = re - im * w, ni = im + re * w; re = nr; im = ni; }
    re += k; p = 1.f / (re * re + im * im);
  } else {                                           /* two poles, Q from resonance */
    const float q = 0.6f + 13.f * r * r * r, a = 1.f - w * w, b = w / q, d = a * a + b * b;
    p = type == 1 ? 1.f / d : (type == 2 ? (b * b) / d : (w * w * w * w) / d);
  }
  return 10.f * log10f_(p < 1e-12f ? 1e-12f : p);
}

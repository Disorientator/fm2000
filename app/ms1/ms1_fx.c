#include <stddef.h>
#include "ms1_fx.h"
#include "ms1_math.h"
#include "ms1_size.h"

/* MS2000 tables (Korg MIDI Implementation T-12, T-13, T-2) */
static const float kHiHz[30] MS1_AUDIO_DATA = {1000,1250,1500,1750,2000,2250,2500,2750,3000,3250,3500,3750,4000,4250,4500,4750,5000,5250,5500,5750,6000,7000,8000,9000,10000,11000,12000,14000,16000,18000};
static const float kLoHz[30] MS1_AUDIO_DATA = {40,50,60,80,100,120,140,160,180,200,220,240,260,280,300,320,340,360,380,400,420,440,460,480,500,600,700,800,900,1000};
/* note value as a fraction of a whole note: 1/32 1/24 1/16 1/12 3/32 1/8 1/6 3/16 1/4 1/3 3/8 1/2 2/3 3/4 1/1 */
static const float kSyncFrac[15] MS1_AUDIO_DATA = {1.f/32,1.f/24,1.f/16,1.f/12,3.f/32,1.f/8,1.f/6,3.f/16,1.f/4,1.f/3,3.f/8,1.f/2,2.f/3,3.f/4,1.f};

/* Delay measured on a real MS2000 (2026-11): the Time knob gives the spacing of the echoes, the Depth knob is the feedback only
 * (each echo is the previous one times F, so the first echo is also F times the dry sound).  Echoes stay full-bandwidth. */
static const float kDlyV[9] MS1_AUDIO_DATA = { 0.f, 16.f, 32.f, 48.f, 64.f, 80.f, 96.f, 112.f, 127.f };
static const float kDlyT[9] MS1_AUDIO_DATA = { 0.045f, 0.075f, 0.118f, 0.172f, 0.222f, 0.334f, 0.447f, 0.61f, 1.65f };
static const float kDlyF[9] MS1_AUDIO_DATA = { 0.f, 0.075f, 0.138f, 0.209f, 0.266f, 0.43f, 0.60f, 0.79f, 0.89f };

void ms1_fx_decode(const uint8_t *p, struct ms1_fxparam *o) {
  o->dlySync = p[19] >> 7; o->dlyBase = p[19] & 15; if (o->dlyBase > 14) o->dlyBase = 14;
  o->dlyTime = p[20] & 127; o->dlyDepth = p[21] & 127; o->dlyType = p[22] > 2 ? 0 : p[22];
  o->mfxSpeed = p[23] & 127; o->mfxDepth = p[24] & 127; o->mfxType = p[25] > 2 ? 0 : p[25];
  o->eqHiF = p[26] > 29 ? 29 : p[26]; o->eqHiG = (int8_t)((int)(p[27] & 127) - 64);
  o->eqLoF = p[28] > 29 ? 29 : p[28]; o->eqLoG = (int8_t)((int)(p[29] & 127) - 64);
  if (o->eqHiG > 12) o->eqHiG = 12;
  if (o->eqHiG < -12) o->eqHiG = -12;
  if (o->eqLoG > 12) o->eqLoG = 12;
  if (o->eqLoG < -12) o->eqLoG = -12;
}
MS1_SZ void ms1_fxcal_defaults(struct ms1_fxcal *c) {
  c->enable = 1.f;
  c->dlyMinMs = 1.f; c->dlyMaxMs = 1000.f; c->dlyFbMax = 0.85f; c->dlyLevel = 0.55f; c->dlyDamp = 0.f; c->dlyRatioLR = 0.6667f;
  c->mfxLfoMinHz = 0.25f; c->mfxLfoOct = 5.f; c->mfxMix = 0.8f;
  c->chorusMs = 9.f; c->chorusDepthMs = 4.3f; c->ensMs = 13.f; c->ensDepthMs = 9.0f;
  c->chFloor = 0.96f; c->chPow = 0.62f; c->mixPow = 0.1f; c->chMix = 1.0f; c->phLoHz = 250.f; c->phHiHz = 3500.f; c->phFb = 0.35f;
}

/* EQ shelves as measured on a real MS2000: first-order shelves (about 6 dB/octave, +-12 dB plateau).  The knob frequency is the
 * nominal value; the real mid-gain frequency is 2.35x it for the low shelf and kHiR[idx] x it for the high shelf. */
static const float kHiR[30] MS1_AUDIO_DATA = { 0.510f,0.515f,0.520f,0.525f,0.530f,0.535f,0.543f,0.551f,0.559f,0.567f,0.575f,0.580f,0.585f,0.590f,0.595f,0.600f,0.604f,0.608f,0.612f,0.616f,0.620f,0.664f,0.708f,0.752f,0.796f,0.840f,0.905f,0.970f,1.035f,1.100f };
static MS1_AUDIO_CODE void shelf(struct ms1_biq *q, float sr, float fm, float db, int high) {
  if (fm > 0.45f * sr) fm = 0.45f * sr;
  if (db > 12.f) db = 12.f; else if (db < -12.f) db = -12.f;
  const float g = ms1_powf(10.f, db * (1.f / 20.f)), sg = ms1_powf(10.f, db * (1.f / 40.f));
  /* H(s) = k (1 + s/wz) / (1 + s/wp): high shelf fz = fm/sg, fp = fm*sg (HF gain g); low shelf fz = fm*sg, fp = fm/sg, k = g */
  const float fz = high ? fm / sg : fm * sg, fp = high ? fm * sg : fm / sg, k = high ? 1.f : g;
  const float lim = 0.45f * sr, fz2 = fz > lim ? lim : fz, fp2 = fp > lim ? lim : fp;   /* both corners stay below Nyquist, else the filter goes unstable */
  const float a = ms1_tanf(MS1_PI * fz2 / sr), b = ms1_tanf(MS1_PI * fp2 / sr);
  const float r = 1.f / (b + 1.f);
  q->b0 = k * (b / a) * (a + 1.f) * r; q->b1 = k * (b / a) * (a - 1.f) * r; q->b2 = 0.f;
  q->a1 = (b - 1.f) * r; q->a2 = 0.f;
}
static const float kMfxV[8] MS1_AUDIO_DATA = {0, 16, 32, 48, 64, 80, 96, 127};
static const float kMfxHz[3][8] MS1_AUDIO_DATA = {   /* LFO rate (Hz) vs speed: chorus, ensemble, phaser; fitted so the tone sidebands match the real unit */
  {0.10f, 0.13f, 0.42f, 1.58f, 4.8f, 10.f, 13.3f, 16.f},
  {0.10f, 0.13f, 0.25f, 1.08f, 3.2f, 7.7f, 10.7f, 12.3f},
  {0.05f, 0.10f, 0.38f, 0.85f, 1.5f, 2.4f, 3.4f, 6.f} };
MS1_SZ void ms1_fx_init(struct ms1_fx *f, float sr) {
  uint8_t *b = (uint8_t *)f;
  for (size_t i = 0; i < sizeof *f; i++) { b[i] = 0; __asm__ volatile("" ::: "memory"); }
  ms1_fxcal_defaults(&f->cal); f->sr = sr; f->tempo = 120; f->rng = 0x2545F491u;
}
MS1_SZ void ms1_fx_attach(struct ms1_fx *f, void *mem, unsigned bytes) {
  if (!mem || bytes < MS1_FX_BYTES || ((uintptr_t)mem & 3u)) { f->db[0] = f->db[1] = 0; f->mb[0] = f->mb[1] = 0; return; }
  uint8_t *b = (uint8_t *)mem; for (unsigned i = 0; i < MS1_FX_BYTES; i++) { b[i] = 0; __asm__ volatile("" ::: "memory"); }
  f->mb[0] = (float *)b; f->mb[1] = f->mb[0] + MS1_MFX_LEN;
  f->db[0] = (int16_t *)(f->mb[1] + MS1_MFX_LEN); f->db[1] = f->db[0] + MS1_DELAY_LEN;
}
MS1_AUDIO_CODE void ms1_fx_set(struct ms1_fx *f, const struct ms1_fxparam *p, uint16_t tempo) {
  const struct ms1_fxcal *c = &f->cal;
  { const uint8_t *s8 = (const uint8_t *)p; volatile uint8_t *d8 = (volatile uint8_t *)&f->p; for (size_t i = 0; i < sizeof f->p; i++) d8[i] = s8[i]; }   /* no hidden memcpy call in the audio path */
  f->tempo = tempo < 20 ? 120.f : (float)tempo;
  f->eqLo = p->eqLoG != 0; f->eqHi = p->eqHiG != 0;
  if (f->eqLo) shelf(&f->lo, f->sr, kLoHz[p->eqLoF] * 2.35f, (float)p->eqLoG, 0);
  if (f->eqHi) shelf(&f->hi, f->sr, kHiHz[p->eqHiF] * kHiR[p->eqHiF], (float)p->eqHiG, 1);
  f->mfxOn = p->mfxDepth > 0;
  { const float *hz = kMfxHz[p->mfxType > 2 ? 0 : p->mfxType]; int sg = 0; while (sg < 6 && (float)p->mfxSpeed >= kMfxV[sg + 1]) sg++;
    const float fr = ((float)p->mfxSpeed - kMfxV[sg]) / (kMfxV[sg + 1] - kMfxV[sg]);
    f->mfxInc = hz[sg] * ms1_powf(hz[sg + 1] / hz[sg], fr) / f->sr; }
  f->mfxMix = (p->mfxType == 0 ? c->chMix : c->mfxMix) * ms1_powf(p->mfxDepth * (1.f / 127.f), p->mfxType == 0 ? c->mixPow : 1.f);
  f->dlyOn = p->dlyDepth > 0;
  float sec; int seg = 0; while (seg < 7 && (float)p->dlyDepth >= kDlyV[seg + 1]) seg++;
  { const float fr = ((float)p->dlyDepth - kDlyV[seg]) / (kDlyV[seg + 1] - kDlyV[seg]);
    f->dFb = kDlyF[seg] + (kDlyF[seg + 1] - kDlyF[seg]) * fr; f->dWet = f->dFb; }
  if (p->dlySync) sec = kSyncFrac[p->dlyBase] * 240.f / (float)f->tempo;
  else {
    seg = 0; while (seg < 7 && (float)p->dlyTime >= kDlyV[seg + 1]) seg++;
    const float fr = ((float)p->dlyTime - kDlyV[seg]) / (kDlyV[seg + 1] - kDlyV[seg]);
    sec = kDlyT[seg] * ms1_powf(kDlyT[seg + 1] / kDlyT[seg], fr);
  }
  float l = sec * f->sr;
  const float full = (float)(MS1_DELAY_LEN - 4);
  const uint8_t half = l > full;
  if (half) l *= 0.5f;
  const float mx = full;
  f->dTgt[0] = f->dTgt[1] = ms1_clampf(l, 2.f, mx);
  if (half != f->dHalf) { f->dHalf = half; f->dPhase = 0; f->dCur[0] = f->dTgt[0]; f->dCur[1] = f->dTgt[1]; f->dAcc[0] = f->dAcc[1] = f->dPrevT[0] = f->dPrevT[1] = 0.f; }
}

static MS1_AUDIO_CODE void biq_run(struct ms1_biq *q, float *L, float *R, int n) {   /* the same arithmetic as biq() on both channels, with the filter state kept in registers across the block */
  const float b0 = q->b0, b1 = q->b1, b2 = q->b2, a1 = q->a1, a2 = q->a2;
  float lz1 = q->z1[0], lz2 = q->z2[0], rz1 = q->z1[1], rz2 = q->z2[1];
  for (int i = 0; i < n; i++) {
    float x = L[i], y = b0 * x + lz1; lz1 = b1 * x - a1 * y + lz2; lz2 = b2 * x - a2 * y; L[i] = y;
    x = R[i]; y = b0 * x + rz1; rz1 = b1 * x - a1 * y + rz2; rz2 = b2 * x - a2 * y; R[i] = y;
  }
  q->z1[0] = lz1; q->z2[0] = lz2; q->z1[1] = rz1; q->z2[1] = rz2;
}
static MS1_INLINE float tap(const float *buf, uint32_t w, float d) {
  float pos = (float)w - d; if (pos < 0.f) pos += (float)MS1_MFX_LEN;
  uint32_t i0 = (uint32_t)pos; float fr = pos - (float)i0;
  return buf[i0 & (MS1_MFX_LEN - 1)] * (1.f - fr) + buf[(i0 + 1) & (MS1_MFX_LEN - 1)] * fr;
}
static MS1_AUDIO_CODE float tri_lfo(float a) { a -= (float)(int)a; return 4.f * ms1_absf(a - 0.5f) - 1.f; }   /* measured: the real chorus/ensemble delay is swept by a triangle (constant pitch shift either way), not a sine */
/* mod FX on blocks of 16 samples: control values once per block, delay time ramped across it */
static MS1_AUDIO_CODE void mod_fx(struct ms1_fx *f, float *L, float *R, int n) {
  const struct ms1_fxcal *c = &f->cal; const float sr = f->sr, mix = f->mfxMix; const int type = f->p.mfxType;
  const float dn = f->p.mfxDepth * (1.f / 127.f);
  for (int o = 0; o < n; o += 16) {
    const int m = n - o < 16 ? n - o : 16; const float inv = 1.f / (float)m;
    float *l = L + o, *r = R + o;
    float ph0 = f->mfxPh; f->mfxPh += f->mfxInc * (float)m; if (f->mfxPh >= 1.f) f->mfxPh -= 1.f;
    if (type == 2) {                                       /* phaser: 6 first-order all-pass stages */
      float g[2];
      for (int ch = 0; ch < 2; ch++) {
        float ph = ph0 + ch * 0.25f; if (ph >= 1.f) ph -= 1.f;
        float s = 0.5f + 0.5f * ms1_sinf(2.f * MS1_PI * ph);
        float hz = c->phLoHz * ms1_powf(c->phHiHz / c->phLoHz, s * (0.35f + 0.65f * dn));
        float t = ms1_tanf(MS1_PI * ms1_minf(hz, 0.45f * sr) / sr); g[ch] = (t - 1.f) / (t + 1.f);
      }
      for (int i = 0; i < m; i++) {
        float in[2] = {l[i], r[i]}, out[2];
        for (int ch = 0; ch < 2; ch++) {
          float x = in[ch] + f->phFbS[ch] * c->phFb;
          for (int k = 0; k < 6; k++) { float y = g[ch] * x + f->ap[ch][k]; f->ap[ch][k] = x - g[ch] * y; x = y; }
          f->phFbS[ch] = x; out[ch] = 0.7f * (in[ch] + x * mix * 1.2f) / (1.f + 0.4f * mix);
        }
        l[i] = out[0]; r[i] = out[1];
      }
    } else {
      for (int i = 0; i < m; i++) { f->mb[0][(f->mw + (uint32_t)i) & (MS1_MFX_LEN - 1)] = l[i]; f->mb[1][(f->mw + (uint32_t)i) & (MS1_MFX_LEN - 1)] = r[i]; }
      for (int i = 0; i < m; i++) {
        const float fi = (float)i * inv; const uint32_t w = (f->mw + (uint32_t)i) & (MS1_MFX_LEN - 1);
        float wl, wr;
        float ph = ph0 + (f->mfxInc * (float)m) * fi;
        if (type == 0) {                                   /* chorus / flanger: one tap per channel, quadrature LFOs */
          float base = c->chorusMs * 0.001f * sr, dep = c->chorusDepthMs * 0.001f * sr * (c->chFloor - c->chPow * (dn < 0.6f ? dn : 0.6f));
          float a = ph - (float)(int)ph, b = a + 0.25f; b -= (float)(int)b;
          wl = tap(f->mb[0], w, base + dep * tri_lfo(a)); wr = tap(f->mb[1], w, base + dep * tri_lfo(b));
        } else {                                           /* ensemble: three taps, 120 degrees apart */
          float base = c->ensMs * 0.001f * sr, dep = c->ensDepthMs * 0.001f * sr * (0.3f + 0.7f * dn);
          float s0 = ph - (float)(int)ph, s1 = s0 + 0.3333f, s2 = s0 + 0.6667f; s1 -= (float)(int)s1; s2 -= (float)(int)s2;
          float e0 = tri_lfo(s0), e1 = tri_lfo(s1), e2 = tri_lfo(s2);
          wl = 0.5f * (tap(f->mb[0], w, base + dep * e0) + tap(f->mb[0], w, base + dep * e1));
          wr = 0.5f * (tap(f->mb[1], w, base + dep * e1) + tap(f->mb[1], w, base + dep * e2));
        }
        l[i] = 0.8f * (l[i] + wl * mix) / (1.f + 0.5f * mix); r[i] = 0.8f * (r[i] + wr * mix) / (1.f + 0.5f * mix);
      }
      f->mw = (f->mw + (uint32_t)m) & (MS1_MFX_LEN - 1);
    }
  }
}
static MS1_AUDIO_CODE void delay_fx(struct ms1_fx *f, float *L, float *R, int n) {
  const float fb = f->dFb, wet = f->dWet, damp = f->cal.dlyDamp; const int typ = f->p.dlyType; const uint8_t half = f->dHalf;
  for (int i = 0; i < n; i++) {
    f->dCur[0] += (f->dTgt[0] - f->dCur[0]) * 0.0006f; f->dCur[1] += (f->dTgt[1] - f->dCur[1]) * 0.0006f;
    if (half && !f->dPhase) { f->dAcc[0] = L[i]; f->dAcc[1] = R[i]; f->dPhase = 1;   /* first sample of a pair: hold the last echo output */
      L[i] += f->dPrevT[0]; R[i] += f->dPrevT[1]; continue; }
    float xl = L[i], xr = R[i];
    if (half) { xl = 0.5f * (f->dAcc[0] + xl); xr = 0.5f * (f->dAcc[1] + xr); f->dPhase = 0; }
    float t[2];
    for (int ch = 0; ch < 2; ch++) {
      float pos = (float)f->dw - f->dCur[ch]; if (pos < 0.f) pos += (float)MS1_DELAY_LEN;
      uint32_t i0 = (uint32_t)pos; float fr = pos - (float)i0; uint32_t i1 = i0 + 1 >= MS1_DELAY_LEN ? 0 : i0 + 1; if (i0 >= MS1_DELAY_LEN) i0 = 0;
      t[ch] = ((float)f->db[ch][i0] * (1.f - fr) + (float)f->db[ch][i1] * fr) * (4.f / 32767.f);   /* stored at 1/4 scale: 12 dB of headroom before the 16-bit clamp */
      f->dDamp[ch] += (t[ch] - f->dDamp[ch]) * (1.f - damp); t[ch] = f->dDamp[ch];
    }
    float wl, wr, oL, oR;
    if (typ == 1) { /* cross: each channel's echo feeds the other (a centred source then sounds like type 0) */ wl = xl + fb * t[1]; wr = xr + fb * t[0]; oL = wet * t[0]; oR = wet * t[1]; }
    else if (typ == 2) { /* L/R: ping-pong, first echo on the left at T, then right at 2T, each hop costs F (as measured in the MS2000's DSP) */
      wl = 0.5f * (xl + xr) + fb * t[1]; wr = fb * t[0]; oL = wet * t[0]; oR = wet * t[1]; }
    else { wl = xl + fb * t[0]; wr = xr + fb * t[1]; oL = wet * t[0]; oR = wet * t[1]; }
    { /* round with triangular dither: the 16-bit store otherwise turns quiet echo tails into grainy quantisation noise */
      uint32_t r = f->rng; r ^= r << 13; r ^= r >> 17; r ^= r << 5; f->rng = r;
      const float d0 = (float)(r & 0xFFFFu) * (1.f / 65536.f), d1 = (float)(r >> 16) * (1.f / 65536.f);
      const float dl = d0 + d1 - 1.f;
      r ^= r << 13; r ^= r >> 17; r ^= r << 5; f->rng = r;
      const float e0 = (float)(r & 0xFFFFu) * (1.f / 65536.f), e1 = (float)(r >> 16) * (1.f / 65536.f);
      const float dr = e0 + e1 - 1.f;
      f->db[0][f->dw] = (int16_t)((int32_t)(ms1_clampf(wl * 0.25f, -1.f, 1.f) * 32767.f + dl + 32768.5f) - 32768);
      f->db[1][f->dw] = (int16_t)((int32_t)(ms1_clampf(wr * 0.25f, -1.f, 1.f) * 32767.f + dr + 32768.5f) - 32768);
    }
    if (++f->dw >= MS1_DELAY_LEN) f->dw = 0;
    if (half) { L[i] += 0.5f * (f->dPrevT[0] + oL); R[i] += 0.5f * (f->dPrevT[1] + oR); f->dPrevT[0] = oL; f->dPrevT[1] = oR; }
    else { L[i] += oL; R[i] += oR; }
  }
}
/* Safety net: if anything in the effects ever produces a non-finite or runaway value, silence the block and clear all effect state,
 * so the engine recovers by itself instead of staying dead. */
static MS1_AUDIO_CODE void fx_recover(struct ms1_fx *f, float *L, float *R, int n) {
  volatile float *z;
  for (int i = 0; i < n; i++) { L[i] = 0.f; R[i] = 0.f; }
  z = f->lo.z1; z[0] = z[1] = 0.f; z = f->lo.z2; z[0] = z[1] = 0.f; z = f->hi.z1; z[0] = z[1] = 0.f; z = f->hi.z2; z[0] = z[1] = 0.f;
  for (int c = 0; c < 2; c++) { volatile float *a = f->ap[c]; for (int k = 0; k < 6; k++) a[k] = 0.f; f->phFbS[c] = 0.f; f->dAcc[c] = 0.f; f->dPrevT[c] = 0.f; f->dDamp[c] = 0.f; }
  { volatile float *m0 = f->mb[0], *m1 = f->mb[1]; for (int i = 0; i < MS1_MFX_LEN; i++) { m0[i] = 0.f; m1[i] = 0.f; } }
  { volatile int16_t *d0 = f->db[0], *d1 = f->db[1]; for (int i = 0; i < MS1_DELAY_LEN; i++) { d0[i] = 0; d1[i] = 0; } }
}
static MS1_AUDIO_CODE int fx_bad(const float *L, const float *R, int n) {
  float s = 0.f; for (int i = 0; i < n; i += 8) { float a = L[i] + R[i]; s += a * 0.f; if (!(a > -64.f && a < 64.f)) return 1; }
  return !(s == 0.f);
}
MS1_AUDIO_CODE void ms1_fx_process(struct ms1_fx *f, float *L, float *R, int n) {
  if (f->cal.enable < 0.5f || !f->db[0]) return;
  if (f->mfxOn) mod_fx(f, L, R, n);
  if (f->dlyOn) delay_fx(f, L, R, n);
  if (f->eqLo) biq_run(&f->lo, L, R, n);
  if (f->eqHi) biq_run(&f->hi, L, R, n);
  if (fx_bad(L, R, n)) fx_recover(f, L, R, n);
}

#include "ms1_synth.h"
#include <stdlib.h>
#include "ms1_math.h"
#include <string.h>

/* Audio-side code must not call libc (Flash programming safety).  These helpers are plain
 * loops; build this file with -fno-builtin (clang) / -fno-tree-loop-distribute-patterns (gcc)
 * so the compiler does not turn them back into memset/memcpy calls. */
static MS1_INLINE void zero_bytes(void *p, size_t n) { volatile uint8_t *d = (volatile uint8_t *)p; while (n--) *d++ = 0; }
typedef uint32_t __attribute__((may_alias)) ms1_word_t;
typedef uint16_t __attribute__((may_alias)) ms1_half_t;
static MS1_AUDIO_CODE __attribute__((noinline)) void copy_bytes(void *dst, const void *src, size_t n) {   /* words when both ends are 4-byte aligned, halfwords when 2-byte aligned (a timbre inside the program is), else bytes; same bytes either way */
  const uintptr_t a = (uintptr_t)dst | (uintptr_t)src | (uintptr_t)n;
  if (!(a & 3U)) { volatile ms1_word_t *d = (volatile ms1_word_t *)dst; const ms1_word_t *s = (const ms1_word_t *)src; n >>= 2; while (n--) *d++ = *s++; return; }
  if (!(a & 1U)) { volatile ms1_half_t *d = (volatile ms1_half_t *)dst; const ms1_half_t *s = (const ms1_half_t *)src; n >>= 1; while (n--) *d++ = *s++; return; }
  volatile uint8_t *d = (volatile uint8_t *)dst; const uint8_t *s = (const uint8_t *)src; while (n--) *d++ = *s++;
}

/* out-of-line math (declared in ms1_math.h) */
MS1_AUDIO_CODE __attribute__((noinline)) float ms1_exp2f(float x) { return ms1_exp2f_i(x); }
MS1_AUDIO_CODE __attribute__((noinline)) float ms1_log2f(float x) { return ms1_log2f_i(x); }
MS1_AUDIO_CODE __attribute__((noinline)) float ms1_powf(float x, float y) { return ms1_powf_i(x, y); }
MS1_AUDIO_CODE __attribute__((noinline)) float ms1_sinf(float x) { return ms1_sinf_i(x); }

/* ================================================================ calibration */
void ms1_calib_defaults(struct ms1_calib *c) {
  static const struct ms1_calib d = {
    52.771f, 9.183f, 8.0886f, 2.3344f, 3.4f, 5.25f,
    12.f, 1.0f, 3.f,
    0.0234f, 10.133f, 0.0098f, 121.72f, 3.1988f,
    0.1f, 9.f, 2.f,
    { 0.f, 40.f, 80.f, 100.f, 110.f, 127.f },
    { 0.6f, 1.943f, 4.792f, 17.811f, 76.819f, 64.768f },
    { 1.0f, 1.67f, 2.985f, 1.933f, 2.323f, 2.922f },
    { 0.0f, -9.93f, -10.636f, -17.15f, -48.62f, -43.525f },
    { 0.699f, 8.0f, 1.433f, 5.375f, 8.0f, 0.679f },
    { 0.55f, 1.542f, 3.974f, 1.0f, 2.924f, 19.67f },
    { 5.007f, 1.185f, 0.3f, 2.744f, 1.479f, 0.821f },
    { 0.0f, 0.8862f, -12.87f, -26.84f, -29.1f, 15.57f },
    3.0355f, 0.4481f, -19.516f, -5.2706f, 0.895f,
    0.30f, 0.8074f, 0.05f, 2.7964f, 121.72f,
    1.0f, 1.f, 3.f,
    { 0.f, 2.8820f, 3.2588f, 3.2589f, 3.99f, 4.1f },            /* lkK: LPF24 ladder feedback */
    { -8.2567f, -0.7639f, -5.618f, -7.4835f, 0.f, 0.f },       /* lkG: gain dB */
    { 0.5142f, 0.8574f, 0.8824f, 0.8824f, 1.f, 1.f },          /* lkM: pole frequency / peak frequency */
    1.0f,
    { {3.1297f, -18.8873f, -12.1083f, -9.6988f, -25.9273f, -25.9273f, -25.9273f}, {-12.6502f, 9.3151f, 6.3f, -18.9731f, -34.8777f, -34.8777f, -34.8777f} },
    { 0.5006f, 0.8804f, 0.9662f, 0.9912f, 1.f, 1.f },           /* l2M: LPF12 */
    { 0.8261f, 1.3457f, 2.3291f, 15.1239f, 26.3587f, 26.3719f },   /* l2Q: res 100..127 refitted on single notes at the resonance peak (MS2000 peak level is flat across resonance) */
    { -8.4506f, -7.0999f, -8.0838f, -17.577f, 0.564f, -7.03f },     /* l2G */
    { {-20.6411f, -28.8184f, -30.7961f, -29.2557f, -30.9922f, -30.9922f, -30.9922f}, {-23.0161f, -2.1411f, -17.4397f, -15.427f, -43.2321f, -43.2321f, -43.2321f} },
    0.7271f,
    { 0.5656f, 0.8396f, 0.8587f, 0.9999f, 1.f, 1.f }, { 1.336f, 1.3678f, 3.5081f, 9.4944f, 14.f, 20.f }, { -9.0826f, -4.3611f, 2.3326f, 2.382f, 2.382f, 2.382f },   /* BPF M, Q, G (res 110/127 provisional) */
    { 0.7036f, 0.7348f, 0.7502f, 0.9927f, 1.f, 1.f }, { 0.4551f, 0.8628f, 0.8629f, 0.8688f, 2.f, 4.f }, { -8.475f, -8.0818f, -5.6419f, -8.4861f, -8.4861f, -8.4861f },
    60.f, /* kbdPivot: SOUNDING pitch (played note + timbre transpose) at which cutoff key tracking is neutral; measured on the MS2000: transpose moves the filter by the same slope as the played note */
    0.f, /* lkSlope: extra LPF24 cutoff octaves at the peak of the low-resonance bump (knob 40) */
    1.692f /* kbdPow: no longer used by the filter (see kbd_law); kept so the calibration table layout does not change */,
    0.f /* l24LoK: extra LPF24 ladder feedback at knob 0, fading out by knob 32 */, 0.f /* l24LoDb: LPF24 passband level lift, dB at knob 0 */,
    1.f /* ampSusPow: amp EG sustain level law, level = (sustain/127)^ampSusPow before the squaring */,
    1.3f /* mixPow: oscillator mixer law, level = (mix/127)^mixPow (measured on the MS2000) */, -3.f /* sqrGainDb: square/pulse level against saw */, 2.5f /* triGainDb: triangle level against saw */,
    1e9f /* cutCapHz: upper limit of the filter pole frequency (the real filters stop opening before Nyquist) */,
    0.f /* l12Oct: octaves added to the LPF12/BPF/HPF cutoff above knob 28 (full from knob 64) */,
    0.f /* egHead: the filter EG sweep shrinks as the cutoff knob rises: factor 1 - egHead * knob/127 */,
    2.f /* patchCutPow: exponent of |amount|/63 for virtual patches onto cutoff (1 = linear) */,
    1.33f /* patchCutLfoK: gain of the LFO->cutoff patch law */,
    19.1f /* distDrive: distortion input gain (fitted on the MS2000 distortion sweeps) */, 0.3026f /* distOut: distortion output ceiling */,
    8000.f /* cutSoft24: soft ceiling (Hz, 0 = off) on the LPF24 pole frequency; the real filter top end rolls off well before the knob maximum (fitted on cutoff sweeps) */, 4000.f /* cutSoft12: same for the LPF12 */ };
  *c = d;
}

/* ================================================================ bank / decode */
int ms1_bank_extract(const uint8_t *s, size_t len, int prog, uint8_t out[MS1_PROG_BYTES]) {
  if (len < 7 || s[0] != 0xF0 || s[1] != 0x42 || (s[2] & 0xF0) != 0x30 || s[3] != 0x58) return 0;
  if (s[4] == 0x4C) { if (prog < 0 || prog >= MS1_NUM_PROGS) return 0; }
  else if (s[4] == 0x40) prog = 0;
  else return 0;
  for (int i = 0; i < MS1_PROG_BYTES; i++) {
    size_t b = (size_t)prog * MS1_PROG_BYTES + (size_t)i, grp = b / 7, w = b % 7, pos = 5 + grp * 8;
    if (pos + 1 + w >= len - 1) return 0;
    out[i] = (uint8_t)(s[pos + 1 + w] | (((s[pos] >> w) & 1) << 7));
  }
  return 1;
}
static int8_t sgn(uint8_t v) { return (int8_t)((int)v - 64); }
static void decode_lfo(const uint8_t *t, struct ms1_lfo *l) {
  l->keySync = (t[0] >> 4) & 3; l->wave = t[0] & 3; l->freq = t[1]; l->tempoSync = t[2] >> 7; l->syncNote = t[2] & 31;
}
static void decode_timbre(const uint8_t *t, struct ms1_timbre *o) {
  o->assign = t[1] >> 6; o->trigMulti = (t[1] >> 3) & 1; o->prio = t[1] & 3; o->unisonDetune = t[2];
  o->tune = sgn(t[3]); o->bend = sgn(t[4]); o->transpose = sgn(t[5]); o->vib = sgn(t[6]);
  o->osc1Wave = t[7] & 7; o->osc1c1 = t[8]; o->osc1c2 = t[9]; o->dwgs = t[10] & 63;
  o->osc2Mod = (t[12] >> 4) & 3; o->osc2Wave = t[12] & 3; o->osc2Semi = sgn(t[13]); o->osc2Tune = sgn(t[14]);
  o->porta = t[15] & 127; o->mixO1 = t[16]; o->mixO2 = t[17]; o->mixNoise = t[18];
  o->fType = t[19] & 3; o->fCut = t[20]; o->fRes = t[21]; o->fEgInt = sgn(t[22]); o->fVel = sgn(t[23]); o->fKbd = sgn(t[24]);
  o->ampLevel = t[25]; o->pan = sgn(t[26]); o->ampGate = (t[27] >> 6) & 1; o->dist = t[27] & 1;
  o->ampVel = sgn(t[28]); o->ampKbd = sgn(t[29]);
  o->eg1.a = t[30]; o->eg1.d = t[31]; o->eg1.s = t[32]; o->eg1.r = t[33];
  o->eg2.a = t[34]; o->eg2.d = t[35]; o->eg2.s = t[36]; o->eg2.r = t[37];
  decode_lfo(t + 38, &o->lfo1); decode_lfo(t + 41, &o->lfo2);
  o->seq.on = t[52] >> 7; o->seq.loop = (t[52] >> 6) & 1; o->seq.res = t[52] & 15; o->seq.last = t[53] >> 4; o->seq.type = (t[53] >> 2) & 3; o->seq.keySync = t[53] & 3;
  for (int k = 0; k < 3; k++) {
    const uint8_t *q = t + 54 + 18 * k; o->seq.lane[k].knob = q[0] > 30 ? 0 : q[0]; o->seq.lane[k].smooth = (q[1] & 1) == 0;
    for (int i = 0; i < 16; i++) { int v = (int)(q[2 + i] & 127) - 64; o->seq.lane[k].step[i] = (int8_t)(v > 63 ? 63 : v < -63 ? -63 : v); }
  }
  for (int i = 0; i < 4; i++) {
    o->patch[i].dst = t[44 + 2 * i] >> 4; o->patch[i].src = t[44 + 2 * i] & 15; o->patch[i].amt = sgn(t[45 + 2 * i]);
  }
}
void ms1_decode_program(const uint8_t *p, struct ms1_program *o) {
  memset(o, 0, sizeof *o);
  for (int i = 0; i < 12; i++) o->name[i] = (p[i] >= 32 && p[i] < 127) ? (char)p[i] : ' ';
  o->name[12] = 0;
  o->timbreVoice = p[16] >> 6; o->voiceMode = (p[16] >> 4) & 3; o->splitPoint = p[18];
  o->tempo = (uint16_t)((p[30] << 8) | p[31]); if (o->tempo < 20) o->tempo = 120;
  ms1_fx_decode(p, &o->fx);
  if (o->voiceMode != 3) { decode_timbre(p + 38, &o->t[0]); decode_timbre(p + 146, &o->t[1]); }
}

/* ================================================================ staging (control side) */
static MS1_AUDIO_CODE float interp_tab(const float *kx, const float *ky, float x, int logv) {
  if (x <= kx[0]) return ky[0];
  for (int i = 1; i < 6; i++) if (x <= kx[i]) {
    float t = (x - kx[i - 1]) / (kx[i] - kx[i - 1]);
    return logv ? ky[i - 1] * ms1_powf(ky[i] / ky[i - 1], t) : ky[i - 1] + (ky[i] - ky[i - 1]) * t;
  }
  return ky[5];
}
static MS1_AUDIO_CODE float db2lin(float db) { return ms1_powf(10.f, db / 20.f); }

/* self-oscillation pitch (resonance >= 123) measured on the MS2000 with INIT Saw (key tracking +32, EG1 +24): the keyboard tracking slope was 0.744 oct/oct, the real unit 0.667 (x0.897); small offset so C3 lines up */
#define SO_KBD_FIX 0.103f
#define SO_OFFS_OCT 0.0333f
/* real-unit resonance-peak frequency (Hz) versus cutoff knob, measured by self-oscillation / ringing */
static MS1_AUDIO_CODE float cut_hz(float c) {
  static const float kc[10] MS1_AUDIO_DATA = {0, 16, 32, 48, 64, 80, 96, 112, 120, 127};
  static const float kh[10] MS1_AUDIO_DATA = {70.f, 168.f, 405.f, 1043.f, 2625.f, 6080.f, 11700.f, 17500.f, 20000.f, 22000.f};
  int i = 0; while (i < 8 && c >= kc[i + 1]) i++;
  float t = (c - kc[i]) / (kc[i + 1] - kc[i]); if (t < 0.f) t = 0.f;
  return kh[i] * ms1_powf(kh[i + 1] / kh[i], t);
}
static MS1_AUDIO_CODE float soft_cap(float f, float cap) { if (cap <= 0.f) return f; const float a = f / cap, a2 = a * a; return f / ms1_powf(1.f + a2 * a2, 0.25f); }   /* (f^-4 + cap^-4)^(-1/4) */
/* filter key-tracking amount, measured on the MS2000 with a self-oscillating filter (slope in octaves per octave of pitch: 8->.17 16->.33 24->.50 32->.67 36->.75 44->.92 48->1.00 56->1.53 63->2.00): linear k/48 up to 48, steeper above; returned relative to the value at 63 */
static MS1_AUDIO_CODE float kbd_law(float a) { float x = (a < 0.f ? -a : a); x = x > 63.f ? 63.f : x; const float g = x <= 48.f ? x * (1.f / 96.f) : 0.5f + (x - 48.f) * (1.f / 30.f); return a < 0.f ? -g : g; }
static MS1_AUDIO_CODE float kbd_amt(float a, float p) { float x = (a < 0.f ? -a : a) * (1.f / 63.f); x = x > 1.f ? 1.f : x; x = ms1_powf(x, p); return a < 0.f ? -x : x; }
/* triangular bump over cutoff knob 12..64 (peak at 40): the real LPF24 opens faster than the pole-frequency curve in this range at low resonance */
static MS1_AUDIO_CODE float hump_low(float x) {
  float a = (x - 12.f) * (1.f / 28.f), b = (64.f - x) * (1.f / 24.f);
  a = a < 0.f ? 0.f : (a > 1.f ? 1.f : a); b = b < 0.f ? 0.f : (b > 1.f ? 1.f : b); return a * b;
}
/* Amp virtual patch law, measured on the MS2000 with a saw and EG -> Amp (EG at full level): amount -63..+63 gives gain 0, 0.556, 1, 1.135, 1.58, 2.11 at -63, -32, 0, 16, 32, 63. */
static MS1_AUDIO_CODE float amp_patch_gain(float x) {
  static const float kx[6] MS1_AUDIO_DATA = { -63.f, -32.f, 0.f, 16.f, 32.f, 63.f };
  static const float kg[6] MS1_AUDIO_DATA = { 0.f, 0.556f, 1.f, 1.135f, 1.58f, 2.11f };
  if (x <= kx[0]) return 0.f;
  if (x >= kx[5]) return kg[5] + (x - kx[5]) * 0.017f;
  int i = 0; while (i < 4 && x >= kx[i + 1]) i++;
  return kg[i] + (kg[i + 1] - kg[i]) * (x - kx[i]) / (kx[i + 1] - kx[i]);
}
/* Amp velocity law, measured on the MS2000 at MIDI velocity 100: amount -63, -32, 0, +32, +63 gives gain 0.251, 0.716, 1, 1.413, 2.16.
 * The curve is applied in the log domain and scaled by (velocity - 0.5) / (100/127 - 0.5), so other velocities are an extrapolation. */
static MS1_AUDIO_CODE float amp_vel_gain(float a, float vel) {
  static const float kx[5] MS1_AUDIO_DATA = { -63.f, -32.f, 0.f, 32.f, 63.f };
  static const float kg[5] MS1_AUDIO_DATA = { 0.251f, 0.716f, 1.f, 1.413f, 2.16f };
  if (a <= kx[0]) a = kx[0]; if (a >= kx[4]) a = kx[4];
  int i = 0; while (i < 3 && a >= kx[i + 1]) i++;
  float g = kg[i] + (kg[i + 1] - kg[i]) * (a - kx[i]) / (kx[i + 1] - kx[i]);
  float s = (vel - 0.5f) * (1.f / 0.2874f);
  float r = ms1_powf(g, s); return r > 4.f ? 4.f : r;
}
/* Passband level of the low-pass filters against the cutoff knob at low resonance (host render minus MS2000, inverted): LPF24 and LPF12. */
static MS1_AUDIO_CODE float lpf_pass_db(int type, float cut) {
  static const float kx[7] MS1_AUDIO_DATA = { 0.f, 20.f, 28.f, 40.f, 64.f, 96.f, 127.f };
  static const float k24[7] MS1_AUDIO_DATA = { 0.f, 0.f, 2.4f, 3.1f, -1.0f, -3.3f, -4.4f };
  static const float k12[7] MS1_AUDIO_DATA = { 0.f, 0.f, 0.f, 0.f, 0.f, -1.2f, -2.0f };
  const float *k = type == 0 ? k24 : k12;
  int i = 0; while (i < 5 && cut >= kx[i + 1]) i++;
  float t = (cut - kx[i]) / (kx[i + 1] - kx[i]); t = t < 0.f ? 0.f : (t > 1.f ? 1.f : t);
  return k[i] + (k[i + 1] - k[i]) * t;
}
static MS1_AUDIO_CODE float ladder_extra(const float t[2][7], float w, float cut) {   /* extra gain (linear) at high resonance, per cutoff */
  if (w <= 0.f) return 1.f;
  static const float kx[7] MS1_AUDIO_DATA = {16, 32, 48, 64, 80, 96, 127};
  int i = 0; while (i < 5 && cut >= kx[i + 1]) i++;
  float tt = (cut - kx[i]) / (kx[i + 1] - kx[i]); tt = tt < 0.f ? 0.f : (tt > 1.f ? 1.f : tt);
  float a = t[0][i] + (t[0][i + 1] - t[0][i]) * tt, b = t[1][i] + (t[1][i + 1] - t[1][i]) * tt;
  float db = w <= 1.f ? a * w : a + (b - a) * (w - 1.f);
  return db2lin(db);
}
/* LPF24 audible-band loss at high resonance with a high pole frequency (measured on the MS2000, saw, notes C3/C5 agree): the real filter whistles
 * at 13-18 kHz and the audible band collapses.  dB of attenuation versus pole frequency (Hz, before the soft cap) and resonance knob. */
static MS1_AUDIO_CODE float hires_att_db(float f, float res) {
  static const float kf[5] MS1_AUDIO_DATA = {1000.f, 2000.f, 6000.f, 13000.f, 20000.f};
  static const float kr[4] MS1_AUDIO_DATA = {0.f, 90.f, 100.f, 127.f};   /* nothing below resonance 90: no factory LPF24 patch is that high, and the table is only measured from 100 up */
  static const float tb[5][4] MS1_AUDIO_DATA = {{0,0,0,0},{0,0,0,3.f},{0,0,3.f,23.f},{0,0,19.f,40.f},{0,0,20.f,32.f}};
  if (res <= 90.f) return 0.f;
  int i = 0; while (i < 3 && f >= kf[i + 1]) i++;
  float tf = (f - kf[i]) / (kf[i + 1] - kf[i]); tf = tf < 0.f ? 0.f : (tf > 1.f ? 1.f : tf);
  int j = 1; while (j < 2 && res >= kr[j + 1]) j++;
  float tr = (res - kr[j]) / (kr[j + 1] - kr[j]); tr = tr < 0.f ? 0.f : (tr > 1.f ? 1.f : tr);
  float a = tb[i][j] + (tb[i][j + 1] - tb[i][j]) * tr, b = tb[i + 1][j] + (tb[i + 1][j + 1] - tb[i + 1][j]) * tr;
  return a + (b - a) * tf;
}
/* LPF24 self-oscillation (measured on the MS2000, saw C3, resonance 127): the filter rings as a steady sine at the pole frequency (116 Hz at knob 10 ... 2.6 kHz at knob 64),
 * whatever the note.  Level in dB (output RMS, before the amp EG) against that frequency; it falls away above about 2 kHz and is gone at 6 kHz. */
static MS1_AUDIO_CODE float selfosc_db(float f) {
  static const float kf[9] MS1_AUDIO_DATA = {100.f, 330.f, 660.f, 1045.f, 1660.f, 2630.f, 6000.f, 12000.f, 20000.f};
  static const float kd[9] MS1_AUDIO_DATA = {0.f, 0.f, -8.f, -14.f, -5.f, -23.f, -68.f, -85.f, -100.f};
  if (f <= kf[0]) return kd[0];
  int i = 0; while (i < 7 && f >= kf[i + 1]) i++;
  const float t = (f - kf[i]) / (kf[i + 1] - kf[i]);
  return kd[i] + (kd[i + 1] - kd[i]) * t;
}
#define MS1_NOISE_RING 5.6f   /* extra noise gain at resonance >= 100 (A07 / noise-only references at res 105) */
static MS1_AUDIO_CODE void build_cache(const struct ms1_calib *c, const struct ms1_timbre *tp, struct ms1_tcache *o) {
  float rv = (float)tp->fRes;
  float M = interp_tab(c->resKnot, c->resM, rv, 0), Qa = interp_tab(c->resKnot, c->resQ, rv, 1);
  o->mulA = M * c->sec1Rel; o->rA = 1.f / (2.f * Qa);
  o->mulB = interp_tab(c->resKnot, c->resN, rv, 0);
  o->resGain = db2lin(interp_tab(c->resKnot, c->lkG, rv, 0)); o->lk = interp_tab(c->resKnot, c->lkK, rv, 0); o->lm = interp_tab(c->resKnot, c->lkM, rv, 0); o->resW = rv <= 100.f ? 0.f : (rv <= 110.f ? (rv - 100.f) * 0.1f : 1.f + (rv - 110.f) / 17.f);
  o->wLow = rv >= 60.f ? 0.f : 1.f - rv * (1.f / 60.f);
  { float w = (rv - 80.f) * (1.f / 20.f); w = w < 0.f ? 0.f : (w > 1.f ? 1.f : w); o->noiseG = 1.f + (MS1_NOISE_RING - 1.f) * w; }
  float tM = tp->fType == 2 ? c->bpM : (tp->fType == 3 ? c->hpM : 1.f);
  float tGdb = tp->fType == 2 ? c->bpG : (tp->fType == 3 ? c->hpG : 0.f);
  /* The S-path resonance gain table was fitted on the 12 dB low-pass; applying it to the band-pass drove high-resonance patches
   * 40 dB or more too quiet (e.g. D10 Flashlight, res 100).  A band-pass is already peak-normalised (2*R*bp), so it gets a flat gain,
   * +8 dB over the old fit at res 38 (D01 recording: +12 / +8 / 0 dB at C2 / C4 / C6).  PROVISIONAL: needs more BPF recordings. */
  o->gainS = tp->fType == 2 ? db2lin(tGdb + 8.f) : db2lin(tGdb) * db2lin(interp_tab(c->resKnot, c->s1G, rv, 0));
  o->mulS = tM * interp_tab(c->resKnot, c->s1M, rv, 0);
  o->rS = 1.f / (2.f * interp_tab(c->resKnot, c->s1Q, rv, 1));
  if (tp->fType >= 1) {   /* 12 dB types: SVF at the measured peak frequency, per-type pole scale / Q / gain */
    const float *Mt = tp->fType == 1 ? c->l2M : (tp->fType == 2 ? c->bM : c->hM), *Qt = tp->fType == 1 ? c->l2Q : (tp->fType == 2 ? c->bQ : c->hQ), *Gt = tp->fType == 1 ? c->l2G : (tp->fType == 2 ? c->bG : c->hG);
    o->mulS = interp_tab(c->resKnot, Mt, rv, 0); o->rS = 1.f / (2.f * interp_tab(c->resKnot, Qt, rv, 1)); o->gainS = db2lin(interp_tab(c->resKnot, Gt, rv, 0));
  }
  o->panPatched = 0; for (int i = 0; i < 4; i++) if (tp->patch[i].amt && (tp->patch[i].dst & 7) == 6) o->panPatched = 1;
  float pan = ms1_clampf(tp->pan / 63.f, -1.f, 1.f), pa = (pan + 1.f) * MS1_PI / 4.f;
  o->gl = ms1_cosf(pa) * 1.4142f; o->gr = ms1_sinf(pa) * 1.4142f;
}
/* PLACEHOLDER spectra: the real 64 DWGS waves live in Korg ROM and are not included. */
static void build_dwgs(int n, int16_t tab16[MS1_DWGS_LEN]) {
  float tab[MS1_DWGS_LEN];
  float a0 = (float)n * 0.618034f; a0 -= (float)(int)a0;
  float slope = 0.4f + 0.9f * a0, shift = (float)(n + 1) * 0.0618f;
  for (int i = 0; i < MS1_DWGS_LEN; i++) tab[i] = 0.f;
  for (int k = 1; k <= 16; k++) {
    float a = ms1_powf((float)k, -slope) * (0.6f + 0.4f * ms1_cosf(2.f * MS1_PI * (float)k * shift));
    float p0 = (float)n * (float)k * 0.37f; p0 -= (float)(int)p0; p0 *= 2.f * MS1_PI;
    for (int i = 0; i < MS1_DWGS_LEN; i++) tab[i] += a * ms1_sinf(2.f * MS1_PI * (float)(k * i) / (float)MS1_DWGS_LEN + p0);
  }
  float pk = 1e-6f; for (int i = 0; i < MS1_DWGS_LEN; i++) pk = ms1_maxf(pk, ms1_absf(tab[i]));
  for (int i = 0; i < MS1_DWGS_LEN; i++) tab16[i] = (int16_t)(tab[i] / pk * 32000.f);
}
int (*ms1_wave_hook)(unsigned n, uint8_t *payload) = 0;
#if MS1_USER_WAVES
/* An uploaded wave (harmonic amplitudes and phases measured from the owner's own unit): inverse transform by phasor rotation, peak-normalised like the placeholders.
 * *gain gets the linear level that puts its RMS where a saw of the same measured level would be.  Returns 0 when there is no stored wave n. */
static int build_user(int n, int16_t tab16[MS1_DWGS_LEN], float *gain, uint8_t *two) {
  uint8_t pl[MS1_WAVE_PAYLOAD];
  if (!ms1_wave_hook || n < 0 || n > 63 || ms1_wave_hook((unsigned)n, pl) != 0) return 0;
  const int nh = pl[1];
  if (nh < 1 || nh > MS1_WAVE_MAXH) return 0;
  float tab[MS1_DWGS_LEN];
  for (int i = 0; i < MS1_DWGS_LEN; i++) tab[i] = 0.f;
  for (int k = 1; k <= nh; k++) {
    const int code = pl[1 + k];
    if (!code) continue;
    const float a = ms1_exp2f((float)(code - 255) * (0.4f / 6.0206f));
    const float ph = (float)pl[1 + MS1_WAVE_MAXH + k] * (2.f * MS1_PI / 256.f), dl = 2.f * MS1_PI * (float)k / (float)MS1_DWGS_LEN;
    const float c = ms1_cosf(dl), sn = ms1_sinf(dl);
    float x = ms1_sinf(ph), y = ms1_cosf(ph);
    for (int i = 0; i < MS1_DWGS_LEN; i++) { tab[i] += a * x; const float xn = x * c + y * sn; y = y * c - x * sn; x = xn; }
  }
  float pk = 0.f; for (int i = 0; i < MS1_DWGS_LEN; i++) pk = ms1_maxf(pk, ms1_absf(tab[i]));
  if (pk < 1e-6f) return 0;
  float e = 0.f;
  for (int i = 0; i < MS1_DWGS_LEN; i++) { tab16[i] = (int16_t)(tab[i] / pk * 32000.f); const float q = (float)tab16[i] * (1.f / 32768.f); e += q * q; }
  const float rms = ms1_powf(e * (1.f / (float)MS1_DWGS_LEN), 0.5f);
  if (rms < 1e-4f) return 0;
  float g = ms1_powf(10.f, (float)(int8_t)pl[0] * (0.25f / 20.f)) * 0.57735f / rms;   /* a saw 2*ph-1 has an RMS of 1/sqrt(3) */
  *gain = ms1_clampf(g, 0.05f, 20.f);
  *two = (uint8_t)(pl[MS1_WAVE_PAYLOAD - 1] & 1u);   /* 1: the table holds two cycles of the note (partials at half-integer multiples) */
  return 1;
}
#endif
void ms1_dwgs_preview(int n, int16_t tab16[MS1_DWGS_LEN]) {
#if MS1_USER_WAVES
  float g; uint8_t two; if (build_user(n, tab16, &g, &two)) return;
#endif
  build_dwgs(n, tab16);
}   /* the OSC 1 graph draws the same table the audio uses */
static int stage_from_raw(struct ms1_synth *s, int full) {
  struct ms1_staged *st = &s->stage;
  ms1_decode_program(s->ctlRaw, &st->prog);
  if (st->prog.voiceMode == 3) return -1;
  for (int i = 0; i < 2; i++) {
    build_cache(&s->cal, &st->prog.t[i], &st->tc[i]);
#if MS1_USER_WAVES
    { const int dw = st->prog.t[i].dwgs & 63; float g = 1.f; uint8_t two = 0;
      if (st->prog.t[i].osc1Wave == 5 && build_user(dw, st->dwgs[i], &g, &two)) { s->dwgsG[dw] = g; s->dwgsUser[dw] = 1; s->dwgsTwo[dw] = two; }
      else { if (st->prog.t[i].osc1Wave == 5) s->dwgsUser[dw] = 0, s->dwgsTwo[dw] = 0; build_dwgs(st->prog.t[i].osc1Wave == 5 ? st->prog.t[i].dwgs : 0, st->dwgs[i]); } }
#else
    build_dwgs(st->prog.t[i].osc1Wave == 5 ? st->prog.t[i].dwgs : 0, st->dwgs[i]);
#endif
  }
  st->full = (uint8_t)full;
  MS1_STORE(s->stageReady, 1);
  return 0;
}
int ms1_stage_program(struct ms1_synth *s, const uint8_t p[MS1_PROG_BYTES]) {
  if (MS1_LOAD(s->stageReady)) return -2;
  memcpy(s->ctlRaw, p, MS1_PROG_BYTES); s->editDirty = 0; s->haveProg = 1;
  return stage_from_raw(s, 1);
}
int ms1_edit_byte(struct ms1_synth *s, unsigned off, uint8_t v) {
  if (off >= MS1_PROG_BYTES || !s->haveProg) return -1;
  s->ctlRaw[off] = v; s->editDirty = (off == 16 || s->editDirty == 2) ? 2 : 1;   /* 2 = mode/voice split changed: full re-stage */
  if (MS1_LOAD(s->stageReady)) return -2;
  { int f = s->editDirty == 2; s->editDirty = 0; return stage_from_raw(s, f); }
}
void ms1_control_tick(struct ms1_synth *s) {
  if (s->editDirty && !MS1_LOAD(s->stageReady)) { int f = s->editDirty == 2; s->editDirty = 0; (void)stage_from_raw(s, f); }
}
const uint8_t *ms1_raw_program(const struct ms1_synth *s) { return s->ctlRaw; }

/* ================================================================ lifecycle / events */
void ms1_init(struct ms1_synth *s, float sr) {
  memset(s, 0, sizeof *s);
  ms1_calib_defaults(&s->cal); s->sr = sr; s->rng = 0x1234ABCDu;
  ms1_fxcal_defaults(&s->fx.cal); s->fx.sr = sr; s->fx.tempo = 120; s->fx.rng = 0x2545F491u;
  s->feat = MS1_FEATURES_DEFAULT; s->polyG = 1.f;
  s->midi[1] = 0.55f;   /* MIDI2 virtual-patch source rests at about mid-scale on the MS2000 (fitted on the whole factory bank) */
#ifndef __GCC_PI32V2__
  ms1_fx_attach(&s->fx, calloc(1, MS1_FX_BYTES), MS1_FX_BYTES);   /* host/browser: own memory; the FM-1 app supplies it */
#endif
}
void ms1_set_global_pitch(struct ms1_synth *s, float semitones) { s->gPitch = semitones; }
void ms1_clock_tick(struct ms1_synth *s, int running) { (void)running; s->clkPulse = s->clkPulse + 1U; }
void ms1_clock_lock(struct ms1_synth *s, int on) { s->clkLock = (uint8_t)(on != 0); }
void ms1_set_tempo_ext(struct ms1_synth *s, float bpm) { s->tempoExt = bpm; s->fx.tempo = bpm > 0.f ? bpm : (float)s->prog.tempo; }
void ms1_set_features(struct ms1_synth *s, uint8_t mask) { MS1_STORE(s->feat, (uint8_t)(mask & 15)); }
uint8_t ms1_features(const struct ms1_synth *s) { return s->feat; }
const struct ms1_program *ms1_program(const struct ms1_synth *s) { return &s->prog; }
static int push(struct ms1_synth *s, uint8_t type, uint8_t a, uint8_t b) {
  uint32_t w = s->qw, n = (w + 1) % MS1_QLEN;
  if (n == MS1_LOAD(s->qr)) return -1;
  s->q[w].type = type; s->q[w].a = a; s->q[w].b = b;
  MS1_STORE(s->qw, n);
  return 0;
}
int ms1_note_on(struct ms1_synth *s, uint8_t n, uint8_t v) { return push(s, 0, n & 127, v & 127); }
int ms1_note_off(struct ms1_synth *s, uint8_t n) { return push(s, 1, n & 127, 0); }
int ms1_all_notes_off(struct ms1_synth *s) { return push(s, 2, 0, 0); }
int ms1_pitch_bend(struct ms1_synth *s, unsigned v) { v &= 16383U; return push(s, 3, (uint8_t)(v >> 7), (uint8_t)(v & 127U)); }
int ms1_control_change(struct ms1_synth *s, uint8_t cc, uint8_t v) { return push(s, 4, cc & 127, v & 127); }
int ms1_pressure(struct ms1_synth *s, uint8_t v) { return push(s, 5, v & 127, 0); }
int ms1_note_on_part(struct ms1_synth *s, uint8_t n, uint8_t v, unsigned part) { return push(s, (uint8_t)(part ? 7 : 6), n & 127, v & 127); }
int ms1_note_on_auto(struct ms1_synth *s, uint8_t n, uint8_t v, int part) { return push(s, (uint8_t)(part == 2 ? 12 : (part ? 11 : 10)), n & 127, v & 127); }
int ms1_sync_timbre(struct ms1_synth *s, unsigned part) { return push(s, 13, (uint8_t)part, 0); }
int ms1_note_off_part(struct ms1_synth *s, uint8_t n, unsigned part) { return push(s, (uint8_t)(part ? 9 : 8), n & 127, 0); }

/* Mixer noise level, fitted to the MS2000 (1.0: the real MS2000 noise through filters is quieter, not louder, than white noise here; a 5.6 trial was wrong). */
#define MS1_NOISE_GAIN 1.0f
/* ================================================================ envelopes / lfo / noise */
enum { E_IDLE, E_ATT, E_DEC, E_SUS, E_REL };
__attribute__((unused)) static MS1_AUDIO_CODE float map_time(float v, float tmin, float tmax) { return tmin * ms1_powf(tmax / tmin, v * (1.f / 127.f)); }
/* Amp EG times measured on a real MS2000 (2026-11): knob value -> seconds to run the whole ramp.  The EG output is squared
 * on its way to the amplifier, so sustain S gives (S/127)^2 and a linear ramp / (1-x)^2 decay look like x^2 / (1-x)^4. */
static const float kEgV[9] MS1_AUDIO_DATA = { 0.f, 16.f, 32.f, 48.f, 64.f, 80.f, 96.f, 112.f, 127.f };
static const float kEgAtk[9] MS1_AUDIO_DATA = { 0.02f, 0.06f, 0.14f, 0.32f, 0.60f, 0.84f, 1.13f, 3.8f, 9.4f };
/* Decay / release time, measured on the MS2000 (the emulator's EG agrees with the hardware at every knot of the old 9-point table): flat from 96 to about 102, then steeply
 * up.  A geometric interpolation between 96 and 112 was up to 30 % too long in between, so this table has a knot every 2 to 4 steps from 96 up.  Below 96 it is the old table. */
#define KDEC_N 19
static const float kDecV[KDEC_N] MS1_AUDIO_DATA = { 0.f, 16.f, 32.f, 48.f, 64.f, 80.f, 96.f, 98.f, 100.f, 102.f, 104.f, 106.f, 108.f, 110.f, 112.f, 114.f, 118.f, 122.f, 127.f };
static const float kDecT[KDEC_N] MS1_AUDIO_DATA = { 0.05f, 0.097f, 0.22f, 0.44f, 0.80f, 1.17f, 1.51f, 1.55f, 1.59f, 1.63f, 1.90f, 2.52f, 3.25f, 3.85f, 4.9f, 5.93f, 8.7f, 12.6f, 30.f };
static MS1_AUDIO_CODE float tab_time_dec(float v) {
  int i = 0; while (i < KDEC_N - 2 && v >= kDecV[i + 1]) i++;
  float f = (v - kDecV[i]) / (kDecV[i + 1] - kDecV[i]); f = f < 0.f ? 0.f : f > 1.f ? 1.f : f;
  return kDecT[i] * ms1_powf(kDecT[i + 1] / kDecT[i], f);
}
static MS1_AUDIO_CODE float tab_time(const float *t, float v) {
  int i = 0; while (i < 7 && v >= kEgV[i + 1]) i++;
  float f = (v - kEgV[i]) / (kEgV[i + 1] - kEgV[i]); f = f < 0.f ? 0.f : f > 1.f ? 1.f : f;
  return t[i] * ms1_powf(t[i + 1] / t[i], f);
}
static MS1_AUDIO_CODE void env_gate(struct ms1_env *e, int on) {
  if (on) { e->st = E_ATT; e->t = 0.f; } else if (e->st != E_IDLE) { e->st = E_REL; e->t = 0.f; e->v0 = e->v; }
}
static MS1_AUDIO_CODE float env_tick(struct ms1_env *e, const struct ms1_eg *p, const struct ms1_calib *c, float dt, float shape, float dmax, int amp) {
  switch (e->st) {
    case E_ATT:
      if (amp) {   /* measured: amplitude rises as x^1.2, i.e. EG output x^0.6 before the squaring */
        e->t += dt; float x = e->t / tab_time(kEgAtk, p->a);
        if (x >= 1.f) { e->v = 1.f; e->st = E_DEC; e->t = 0.f; } else e->v = ms1_powf(x, 0.6f);
      } else { e->v += dt / (tab_time(kEgAtk, p->a) * c->eg1T); if (e->v >= 1.f) { e->v = 1.f; e->st = E_DEC; e->t = 0.f; } }
      break;
    case E_DEC: { float sus = amp ? ms1_powf(p->s / 127.f, c->ampSusPow) : p->s / 127.f; e->t += dt; float x = e->t / (tab_time_dec((float)p->d) * (amp ? 1.f : c->eg1T));
      if (x >= 1.f) { e->v = sus; e->st = E_SUS; } else e->v = sus + (1.f - sus) * ms1_powf(1.f - x, shape); } break;
    case E_SUS: e->v = amp ? ms1_powf(p->s / 127.f, c->ampSusPow) : p->s / 127.f; break;
    case E_REL: { e->t += dt; float x = e->t / (tab_time_dec((float)p->r) * (amp ? 1.f : c->eg1T));
      if (x >= 1.f) { e->v = 0.f; e->st = E_IDLE; } else e->v = e->v0 * ms1_powf(1.f - x, shape); } break;
    default: e->v = 0.f;
  }
  return e->v;
}
/* OSC2 TUNE knob (-63..+63) in semitones, measured on the MS2000: 16 -> 1, 32 -> 5, 63 -> 24 (symmetric); linear in between. */
#ifndef NZ_A
#define NZ_A 0.6f
#endif
static MS1_AUDIO_CODE float osc2_tune_semis(int t) {
  static const float kx[9] MS1_AUDIO_DATA = { 0.f, 8.f, 16.f, 24.f, 32.f, 40.f, 48.f, 56.f, 63.f }, ks[9] MS1_AUDIO_DATA = { 0.f, 0.2f, 1.f, 3.f, 5.f, 8.f, 12.f, 18.3f, 24.f };
  float a = (float)(t < 0 ? -t : t), r = ks[8]; int i = 0;
  if (a < kx[8]) { while (i < 7 && a >= kx[i + 1]) i++; r = ks[i] + (a - kx[i]) * (ks[i + 1] - ks[i]) / (kx[i + 1] - kx[i]); }
  return t < 0 ? -r : r;
}
float ms1_osc2_tune_preview(int t) { return osc2_tune_semis(t); }   /* the OSC 2 graph uses the same tune law as the audio */
static const float kNoteRatio[15] MS1_AUDIO_DATA = { 1, .75f, 2.f/3, .5f, .375f, 1.f/3, .25f, .1875f, 1.f/6, .125f, 3.f/32, 1.f/12, 1.f/16, 1.f/24, 1.f/32 };
static MS1_AUDIO_CODE float lfo_hz(const struct ms1_lfo *l, float modOct, float tempo, const struct ms1_calib *c) {
  if (l->tempoSync) return 1.f / ((240.f / (float)tempo) * kNoteRatio[l->syncNote > 14 ? 14 : l->syncNote]);
  return c->lfoMinHz * ms1_exp2f(l->freq / 127.f * c->lfoOct + modOct);
}
static MS1_AUDIO_CODE float lfo_shape(int which, int wave, float ph, float sh) {
  switch (wave) {
    case 0: return 1.f - 2.f * ph;
    case 1: return which == 1 ? (ph < .5f ? 1.f : -1.f) : (ph < .5f ? 1.f : 0.f);
    case 2: return which == 0 ? 4.f * ms1_absf(ph - .5f) - 1.f : ms1_sinf(2.f * MS1_PI * ph);
    default: return sh;
  }
}
static MS1_AUDIO_CODE float noise(struct ms1_synth *s) {
  uint32_t r = s->rng; r ^= r << 13; r ^= r >> 17; r ^= r << 5; s->rng = r;
  return (float)(int32_t)r * (1.f / 2147483648.f);
}
static MS1_INLINE float polyblep(float t, float dt) {
  if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
  if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
  return 0.f;
}
static MS1_INLINE float svf_tick(struct ms1_svf *s, float x, float g, float R, float *bp) {
  float hp = (x - (2.f * R + g) * s->s1 - s->s2) / (1.f + 2.f * R * g + g * g);
  float b = g * hp + s->s1, l = g * b + s->s2;
  s->s1 = g * hp + b; s->s2 = g * b + l; *bp = b; return l;
}

/* ================================================================ voice management */
static MS1_AUDIO_CODE uint8_t priority_note(const struct ms1_part *pt, const struct ms1_timbre *tp, uint8_t *velOut) {
  int best = pt->stackN - 1;
  if (tp->prio == 1 || tp->prio == 2) {
    best = 0;
    for (int i = 1; i < pt->stackN; i++)
      if ((tp->prio == 1 && pt->stack[i] < pt->stack[best]) || (tp->prio == 2 && pt->stack[i] > pt->stack[best])) best = i;
  }
  *velOut = pt->stackVel[best]; return pt->stack[best];
}
static MS1_AUDIO_CODE int alloc_voice(struct ms1_synth *s, const struct ms1_part *pt) {
  for (int i = pt->first; i < pt->first + pt->n; i++) if (!s->v[i].active) return i;
  int best = -1; uint32_t bestAge = 0xFFFFFFFFu;
  for (int pass = 0; pass < 2 && best < 0; pass++)
    for (int i = pt->first; i < pt->first + pt->n; i++)
      if ((pass == 1 || !s->v[i].gated) && s->v[i].age < bestAge) { bestAge = s->v[i].age; best = i; }
  return best;
}
static MS1_AUDIO_CODE void start_voice(struct ms1_synth *s, int vi, int pi, uint8_t note, uint8_t vel, float detune, int glide, int retrig) {
  struct ms1_voice *v = &s->v[vi]; const struct ms1_timbre *tp = &s->prog.t[pi];
  int was = v->active;
  if (!was) { zero_bytes(v, sizeof *v); v->part = (uint8_t)pi; v->pitch = note; }
  v->note = note; v->vel = vel; v->detune = detune; v->target = note;
  if (!glide || tp->porta == 0) v->pitch = note;
  else if (!was) v->pitch = s->part[pi].lastPitch > 0.f ? s->part[pi].lastPitch : (float)note;
  v->active = 1;
  if (retrig) {
    env_gate(&v->eg1, 1); env_gate(&v->eg2, 1); v->gated = 1; v->age = ++s->ageCtr;
    if (tp->lfo1.keySync == 2) { v->lfoPh[0] = 0; v->lfoSh[0] = noise(s); }
    if (tp->lfo2.keySync == 2) { v->lfoPh[1] = 0; v->lfoSh[1] = noise(s); }
  }
}
static MS1_AUDIO_CODE void release_voice(struct ms1_voice *v) {
  if (!v->gated) return;
  v->gated = 0; env_gate(&v->eg1, 0); env_gate(&v->eg2, 0);
}
static MS1_AUDIO_CODE void sync_timbre(struct ms1_synth *s, int pi) {
  struct ms1_part *pt = &s->part[pi]; const struct ms1_timbre *tp = &s->prog.t[pi];
  if (tp->seq.on && tp->seq.keySync) { s->ms[pi].pos = 0; s->ms[pi].t = 0.f; s->ms[pi].running = 1; s->ms[pi].bt = 0.f; s->ms[pi].p0 = s->clkPulse; }
  if (tp->lfo1.keySync == 1) { pt->lfoPh[0] = 0; pt->lfoSh[0] = noise(s); }
  if (tp->lfo2.keySync == 1) { pt->lfoPh[1] = 0; pt->lfoSh[1] = noise(s); }
}
static MS1_AUDIO_CODE void part_note_on(struct ms1_synth *s, int pi, uint8_t note, uint8_t vel) {
  struct ms1_part *pt = &s->part[pi]; const struct ms1_timbre *tp = &s->prog.t[pi];
  if (pt->stackN == 0 && !s->autoNote) sync_timbre(s, pi);
  int k = 0;
  for (int i = 0; i < pt->stackN; i++) if (pt->stack[i] != note) { pt->stack[k] = pt->stack[i]; pt->stackVel[k] = pt->stackVel[i]; k++; }
  pt->stackN = k; if (pt->stackN < 16) { pt->stack[pt->stackN] = note; pt->stackVel[pt->stackN] = vel; pt->stackN++; }
  if (tp->assign == 1) { int vi = alloc_voice(s, pt); if (vi >= 0) start_voice(s, vi, pi, note, vel, 0.f, 0, 1); return; }
  uint8_t tv, tn = priority_note(pt, tp, &tv);
  int legato = s->v[pt->first].gated && !tp->trigMulti;
  if (tp->assign == 0) { start_voice(s, pt->first, pi, tn, tv, 0.f, 1, !legato); return; }
  for (int i = 0; i < pt->n; i++) {
    float spread = pt->n > 1 ? (2.f * (float)i / (float)(pt->n - 1) - 1.f) : 0.f;
    if (pt->n == 4) spread = (i == 0 ? -1.f : (i == 1 ? -0.5f : (i == 2 ? 0.5f : 1.f)));   /* measured on the MS2000: four unison voices at -d, -d/2, +d/2, +d cents */
    start_voice(s, pt->first + i, pi, tn, tv, spread * tp->unisonDetune, 1, !legato);
  }
}
static MS1_AUDIO_CODE void part_note_off(struct ms1_synth *s, int pi, uint8_t note) {
  struct ms1_part *pt = &s->part[pi]; const struct ms1_timbre *tp = &s->prog.t[pi];
  int k = 0;
  for (int i = 0; i < pt->stackN; i++) if (pt->stack[i] != note) { pt->stack[k] = pt->stack[i]; pt->stackVel[k] = pt->stackVel[i]; k++; }
  pt->stackN = k;
  if (tp->assign == 1) {
    for (int i = pt->first; i < pt->first + pt->n; i++) if (s->v[i].active && s->v[i].gated && s->v[i].note == note) release_voice(&s->v[i]);
    return;
  }
  if (pt->stackN == 0) { for (int i = pt->first; i < pt->first + pt->n; i++) release_voice(&s->v[i]); return; }
  uint8_t tv, tn = priority_note(pt, tp, &tv);
  for (int i = pt->first; i < pt->first + (tp->assign == 2 ? pt->n : 1); i++) { s->v[i].target = tn; s->v[i].note = tn; }
}
static MS1_AUDIO_CODE void do_note_on(struct ms1_synth *s, uint8_t note, uint8_t vel) {
  if (s->prog.voiceMode == 3) return;
  if (s->prog.voiceMode == 0) part_note_on(s, 0, note, vel);
  else if (s->prog.voiceMode == 2) { part_note_on(s, 0, note, vel); part_note_on(s, 1, note, vel); }
  else part_note_on(s, note >= s->prog.splitPoint ? 1 : 0, note, vel);
}
static MS1_AUDIO_CODE void do_note_off(struct ms1_synth *s, uint8_t note) {
  if (s->prog.voiceMode == 3) return;
  for (int p = 0; p < 2; p++) if (s->part[p].on) part_note_off(s, p, note);
}
static MS1_AUDIO_CODE void do_all_off(struct ms1_synth *s) {
  for (int i = 0; i < MS1_VOICES; i++) release_voice(&s->v[i]);
  for (int p = 0; p < 2; p++) s->part[p].stackN = 0;
}
MS1_AUDIO_CODE void ms1_apply_stage(struct ms1_synth *s) {
  if (!MS1_LOAD(s->stageReady)) return;
  copy_bytes(&s->prog, &s->stage.prog, sizeof s->prog); copy_bytes(s->tc, s->stage.tc, sizeof s->tc);
  copy_bytes(s->dwgs, s->stage.dwgs, sizeof s->dwgs);
  ms1_fx_set(&s->fx, &s->prog.fx, s->prog.tempo);
  if (s->tempoExt > 0.f) s->fx.tempo = s->tempoExt;
  if (s->stage.full) {
    zero_bytes(s->v, sizeof s->v); zero_bytes(s->part, sizeof s->part);
    if (s->prog.voiceMode == 0) { s->part[0].on = 1; s->part[0].first = 0; s->part[0].n = MS1_VOICES; }
    else {
      int n1 = s->prog.timbreVoice == 0 ? 1 : (s->prog.timbreVoice == 1 ? 2 : 3);
      if (n1 > MS1_VOICES - 1) n1 = MS1_VOICES - 1;
      s->part[0].on = s->part[1].on = 1; s->part[0].first = 0; s->part[0].n = n1; s->part[1].first = n1; s->part[1].n = MS1_VOICES - n1;
    }
    for (int p = 0; p < 2; p++) { zero_bytes(&s->ms[p], sizeof s->ms[p]); s->ms[p].running = (uint8_t)(s->prog.t[p].seq.keySync == 0); }
    for (int i = 0; i < MS1_VOICES; i++) s->v[i].part = (uint8_t)((s->part[1].on && i >= s->part[1].first) ? 1 : 0);
  }
  MS1_STORE(s->stageReady, 0);
}


/* ================================================================ motion sequencer
 * Three lanes per timbre; each lane adds its step value (-63..+63) to one panel parameter (Korg T-10 list). */
static const float kSeqRes[16] MS1_AUDIO_DATA = { 1.f/48, 1.f/32, 1.f/24, 1.f/16, 1.f/12, 3.f/32, 1.f/8, 1.f/6, 3.f/16, 1.f/4, 1.f/3, 3.f/8, 1.f/2, 2.f/3, 3.f/4, 1.f };
static MS1_AUDIO_CODE uint32_t seq_period(const struct ms1_seqp *q) {
  uint32_t n = (uint32_t)q->last + 1;
  if (q->type == 2) return n > 1 ? 2 * n - 2 : 1;
  if (q->type == 3) return 2 * n;
  return n;
}
static MS1_AUDIO_CODE uint32_t seq_step(const struct ms1_seqp *q, uint32_t pos) {
  uint32_t n = (uint32_t)q->last + 1, k;
  switch (q->type) {
    case 1: return n - 1 - pos % n;
    case 2: k = pos % (n > 1 ? 2 * n - 2 : 1); return k < n ? k : 2 * n - 2 - k;
    case 3: k = pos % (2 * n); return k < n ? k : 2 * n - 1 - k;
    default: return pos % n;
  }
}
static MS1_AUDIO_CODE int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static MS1_AUDIO_CODE void apply_knob(struct ms1_synth *S, int p, struct ms1_timbre *e, int dst, float v, int *rebuild) {
  const int iv = (int)(v + (v < 0 ? -0.5f : 0.5f));
  switch (dst) {
    case 1: S->effPitch[p] += v < -24.f ? -24.f : (v > 24.f ? 24.f : v); break;   /* measured: a pitch lane step is in semitones (1 unit = 1 semitone, range +-24), not scaled from +-63 */
    case 3: e->porta = (uint8_t)clampi(e->porta + iv, 0, 127); break;
    case 4: e->osc1c1 = (int16_t)clampi(e->osc1c1 + iv, -127, 127); break;   /* measured: a negative Control 1 behaves like its mirror image on the saw */
    case 5: e->osc1c2 = (uint8_t)clampi(e->osc1c2 + iv, 0, 127); break;
    case 6: S->effOsc2[p] += v < -24.f ? -24.f : (v > 24.f ? 24.f : v); break;   /* measured: 1 unit = 1 semitone, +-24, like the pitch lane */
    case 7: e->osc2Tune = (int8_t)clampi(e->osc2Tune + iv, -63, 63); break;
    case 8: e->mixO1 = (uint8_t)clampi(e->mixO1 + iv, 0, 127); break;
    case 9: e->mixO2 = (uint8_t)clampi(e->mixO2 + iv, 0, 127); break;
    case 10: e->mixNoise = (uint8_t)clampi(e->mixNoise + iv, 0, 127); break;
    case 11: e->fCut = (uint8_t)clampi(e->fCut + iv, 0, 127); break;
    case 12: e->fRes = (uint8_t)clampi(e->fRes + iv, 0, 127); *rebuild = 1; break;
    case 13: e->fEgInt = (int8_t)clampi(e->fEgInt + iv, -63, 63); break;
    case 14: e->fKbd = (int8_t)clampi(e->fKbd + iv, -63, 63); break;
    case 15: e->ampLevel = (uint8_t)clampi(e->ampLevel + iv, 0, 127); break;
    case 16: e->pan = (int8_t)clampi(e->pan + iv, -63, 63); *rebuild = 1; break;
    case 17: e->eg1.a = (uint8_t)clampi(e->eg1.a + iv, 0, 127); break;
    case 18: e->eg1.d = (uint8_t)clampi(e->eg1.d + iv, 0, 127); break;
    case 19: e->eg1.s = (uint8_t)clampi(e->eg1.s + iv, 0, 127); break;
    case 20: e->eg1.r = (uint8_t)clampi(e->eg1.r + iv, 0, 127); break;
    case 21: e->eg2.a = (uint8_t)clampi(e->eg2.a + iv, 0, 127); break;
    case 22: e->eg2.d = (uint8_t)clampi(e->eg2.d + iv, 0, 127); break;
    case 23: e->eg2.s = (uint8_t)clampi(e->eg2.s + iv, 0, 127); break;
    case 24: e->eg2.r = (uint8_t)clampi(e->eg2.r + iv, 0, 127); break;
    case 25: e->lfo1.freq = (uint8_t)clampi(e->lfo1.freq + iv, 0, 127); break;
    case 26: e->lfo2.freq = (uint8_t)clampi(e->lfo2.freq + iv, 0, 127); break;
    case 27: case 28: case 29: case 30: { int i = dst - 27; e->patch[i].amt = (int8_t)clampi(e->patch[i].amt + iv, -63, 63); *rebuild = 1; } break;
    default: break;   /* 0 None; 2 Step Length is applied in seq_dur() */
  }
}
/* Step duration.  A lane assigned to "Step Length" (knob 2) shifts the resolution INDEX by its step value (measured on the MS2000: resolution 6 with
 * value -3 plays at the resolution-3 speed, +3 at resolution 9; values -6..+6, clamped to the table).  The highest-numbered lane wins. */
static MS1_AUDIO_CODE float seq_dur(struct ms1_synth *S, const struct ms1_seqp *q, uint32_t pos) {
  int idx = q->res & 15;
  for (int k = 2; k >= 0; k--) if (q->lane[k].knob == 2) {
    float v = q->lane[k].step[seq_step(q, pos)];
    idx += (int)(v >= 0.f ? v + 0.5f : v - 0.5f); break;
  }
  if (idx < 0) idx = 0;
  if (idx > 15) idx = 15;
  return kSeqRes[idx] * 240.f / (S->tempoExt > 0.f ? S->tempoExt : (float)S->prog.tempo);
}
/* Advance the sequence of timbre p by dt and build its effective parameters. */
static MS1_AUDIO_CODE void build_effective(struct ms1_synth *S, int p, float dt) {
  const struct ms1_timbre *tp = &S->prog.t[p]; struct ms1_timbre *e = &S->eff[p]; struct ms1_mseq *m = &S->ms[p];
  copy_bytes(e, tp, sizeof *e); copy_bytes(&S->tcEff[p], &S->tc[p], sizeof S->tc[p]);
  S->effPitch[p] = 0.f; S->effOsc2[p] = 0.f;
  if (!(S->feat & MS1_FEAT_SEQ)) return;
  const struct ms1_seqp *q = &tp->seq;
  if (!q->on || !m->running) { if (!q->on) return; }
  float dur = seq_dur(S, q, m->pos);
  if (m->running) {
    if (S->clkLock && S->tempoExt > 0.f) {   /* phase-locked to the external clock: nudge the speed (max 10%) so the played beats follow the pulse count (24 per beat) */
      float err = (float)(int32_t)(S->clkPulse - m->p0) * (1.f / 24.f) - m->bt;
      float rate = 1.f + 0.5f * err; rate = rate < 0.9f ? 0.9f : (rate > 1.1f ? 1.1f : rate);
      dt *= rate; m->bt += dt * S->tempoExt * (1.f / 60.f);
    } else { m->bt = 0.f; m->p0 = S->clkPulse; }
    m->t += dt;
    while (m->t >= dur) {
      m->t -= dur; m->pos++; dur = seq_dur(S, q, m->pos);
      if (!q->loop && m->pos >= seq_period(q)) { m->pos = seq_period(q) - 1; m->running = 0; m->t = 0.f; break; }
    }
  }
  const float fr = m->running ? m->t / dur : 0.f; int rebuild = 0;
  uint32_t cur = seq_step(q, m->pos), nxt = seq_step(q, m->running ? m->pos + 1 : m->pos);
  for (int k = 0; k < 3; k++) if (q->lane[k].knob) {
    float a = q->lane[k].step[cur], b = q->lane[k].step[nxt];
    apply_knob(S, p, e, q->lane[k].knob, q->lane[k].smooth ? a + (b - a) * fr : a, &rebuild);
  }
  if (rebuild) build_cache(&S->cal, e, &S->tcEff[p]);
}

/* Step of the motion sequence that is playing now (control task, for the panel LEDs); -1 when the sequence is off. */
int ms1_seq_step(const struct ms1_synth *s, unsigned part) {
  if (part > 1 || !(s->feat & MS1_FEAT_SEQ) || !s->prog.t[part].seq.on) return -1;
  return (int)seq_step(&s->prog.t[part].seq, s->ms[part].pos);
}

/* Portamento time, measured on the MS2000 with a 24-semitone legato jump: the glide is LINEAR in pitch.  Seconds per semitone against the parameter
 * (glide time for 24 semitones: 0.1 s at 20, 0.24 s at 40, 0.56 s at 64, 2.0 s at 100, about 30 s at 127).  Constant rate is assumed for other intervals. */
static MS1_AUDIO_CODE float porta_sec_per_st(int p) {
  static const float kp[7] MS1_AUDIO_DATA = { 0.f, 7.f, 20.f, 40.f, 64.f, 100.f, 127.f };
  static const float ks[7] MS1_AUDIO_DATA = { 0.0005f, 0.0015f, 0.0044f, 0.0100f, 0.0233f, 0.0855f, 1.3f };
  float x = (float)p; if (x <= 0.f) return 0.0005f; if (x >= 127.f) return ks[6];
  int i = 0; while (i < 5 && x >= kp[i + 1]) i++;
  float t = (x - kp[i]) / (kp[i + 1] - kp[i]);
  return ks[i] * ms1_powf(ks[i + 1] / ks[i], t);
}
/* Level of the DWGS placeholder waves against the real ones (dB), fitted on the factory bank recordings; waves never heard in the bank get the global lift only. */
static MS1_AUDIO_CODE float dwgs_gain_db(int w) {
  static const float k[64] MS1_AUDIO_DATA = {
    5.7f, 0.0f, -2.8f, 0.0f, 4.8f, 1.4f, 0.0f, 0.0f,
    0.0f, 0.0f, 0.0f, 0.0f, 4.8f, 0.0f, -0.6f, 0.0f,
    0.0f, 0.0f, 0.0f, 0.0f, -1.8f, 0.0f, 0.0f, -0.1f,
    0.0f, -0.9f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
    -1.9f, -2.0f, -0.8f, 0.5f, 2.2f, 0.0f, 0.0f, 0.0f,
    1.9f, 0.0f, 0.0f, 0.0f, 2.3f, 0.0f, -1.0f, 0.0f,
    0.0f, 0.0f, 2.9f, 0.0f, 0.0f, 0.0f, 4.1f, 0.0f,
    0.0f, 3.3f, 0.0f, -1.2f, 0.8f, 0.0f, 0.0f, 0.0f };
  return 3.0f + k[w & 63];
}
static MS1_AUDIO_CODE float wave_gain(const struct ms1_calib *c, int w) { return w == 1 ? db2lin(c->sqrGainDb) : (w == 2 ? db2lin(c->triGainDb) : 1.f); }
/* ================================================================ DSP */
static MS1_AUDIO_CODE void render_voice(struct ms1_synth *S, struct ms1_voice *v, int n, float *L, float *R) {
  const struct ms1_calib *cal = &S->cal; const float sr = S->sr;
  const struct ms1_timbre *tp = &S->eff[v->part]; const struct ms1_part *pt = &S->part[v->part];
  const struct ms1_tcache *tc = &S->tcEff[v->part];
  const float dt = (float)n / sr, nyq = 0.45f * sr;
  float eg1 = env_tick(&v->eg1, &tp->eg1, cal, dt, cal->eg1Shape, cal->dec1Max, 0), eg2 = env_tick(&v->eg2, &tp->eg2, cal, dt, 2.0f, cal->decMax, 1);
  if (tp->porta && v->pitch != v->target) {
    const float step = dt / porta_sec_per_st(tp->porta), d = v->target - v->pitch;
    v->pitch = ms1_absf(d) <= step ? v->target : v->pitch + (d > 0.f ? step : -step);
  } else v->pitch = v->target;
  S->part[v->part].lastPitch = v->pitch;
  const float kbd = ((float)v->note - 60.f) / 60.f, vel = v->vel / 127.f;
  float lfo1;
  if (tp->lfo1.keySync == 2) {
    v->lfoPh[0] += lfo_hz(&tp->lfo1, 0, S->tempoExt > 0.f ? S->tempoExt : (float)S->prog.tempo, cal) * dt;
    if (v->lfoPh[0] >= 1.f) { v->lfoPh[0] -= 1.f; v->lfoSh[0] = noise(S); }
    lfo1 = lfo_shape(0, tp->lfo1.wave, v->lfoPh[0], v->lfoSh[0]);
  } else lfo1 = pt->lfoVal[0];
  float src[8] = { eg1, eg2, lfo1, v->lastLfo2, vel, kbd, S->midi[0], S->midi[1] };
  float m[8] = { 0, 0, 0, 0, 0, 0, 0, 0 }, pSemi[2] = { 0.f, 0.f }, pC1 = 0.f;
  for (int i = 0; i < 4; i++) if (tp->patch[i].amt) {
    const int dd = tp->patch[i].dst & 7;
    if (dd < 2) { pSemi[dd] += src[tp->patch[i].src & 7] * osc2_tune_semis(tp->patch[i].amt); continue; }   /* measured: patch depth to PITCH / OSC2 pitch follows the OSC2 tune curve, +-63 = +-24 semitones */
    if (dd == 2) pC1 += src[tp->patch[i].src & 7] * osc2_tune_semis(tp->patch[i].amt);   /* sine: patch depth to CONTROL 1 follows the tune curve x6.2 */
    float a = tp->patch[i].amt / 63.f;
    if ((tp->patch[i].dst & 7) == 4 && (tp->patch[i].src & 7) >= 2 && (tp->patch[i].src & 7) <= 3 && cal->patchCutPow != 1.f) a = (a < 0.f ? -1.f : 1.f) * cal->patchCutLfoK * (tp->fType == 3 ? 1.5f : 1.f) * ms1_powf(a < 0.f ? -a : a, cal->patchCutPow);   /* measured: cutoff patch depth is convex in the amount */
    m[tp->patch[i].dst & 7] += src[tp->patch[i].src & 7] * a;
  }
  float lfo2;
  if (tp->lfo2.keySync == 2) {
    v->lfoPh[1] += lfo_hz(&tp->lfo2, m[7] * cal->patchLfoFreqOct, S->tempoExt > 0.f ? S->tempoExt : (float)S->prog.tempo, cal) * dt;
    if (v->lfoPh[1] >= 1.f) { v->lfoPh[1] -= 1.f; v->lfoSh[1] = noise(S); }
    lfo2 = lfo_shape(1, tp->lfo2.wave, v->lfoPh[1], v->lfoSh[1]);
  } else lfo2 = pt->lfoVal[1];
  v->lastLfo2 = lfo2;
  float base = v->pitch + tp->transpose + tp->tune / 100.f + v->detune / 100.f + pSemi[0] + S->gPitch
             + S->bend * (float)tp->bend + S->effPitch[v->part] + S->wheel * (tp->vib * (1.f / 63.f)) * cal->vibSemis * lfo2;
  float n1 = base, n2 = base + tp->osc2Semi + S->effOsc2[v->part] + osc2_tune_semis(tp->osc2Tune) + pSemi[1];
  const float inv_sr = 1.f / sr;
  float inc1 = ms1_clampf(440.f * ms1_exp2f((n1 - 69.f) / 12.f) * inv_sr, 1e-5f, 0.45f);
  float inc2 = ms1_clampf(440.f * ms1_exp2f((n2 - 69.f) / 12.f) * inv_sr, 1e-5f, 0.45f);
  const float c1raw = ms1_clampf((float)tp->osc1c1 + m[2] * 127.f, -127.f, 127.f);
  float c1 = ms1_clampf(c1raw, 0.f, 127.f), c2 = tp->osc1c2;
  float width = ms1_clampf(0.5f - c1 / 127.f * 0.45f + c2 / 127.f * lfo2 * 0.45f, 0.05f, 0.95f);
  const float c1s = ms1_clampf((float)tp->osc1c1 + 6.2f * pC1 + tp->osc1c2 * lfo1, 0.f, 127.f);
  const float sineDev = 1.8f * c1s * c1s * inv_sr;   /* measured: sine CONTROL 1 = FM by OSC2's waveform, deviation 1.8*c1^2 Hz (absolute, independent of the note), works with OSC2 mix 0 */
  float fg0 = 0, fg1 = 0, fR = 0.15f;
  if (tp->osc1Wave == 4) {
    float sh = ms1_exp2f((c1 - 64.f) / 64.f);
    fg0 = ms1_tanf(MS1_PI * ms1_clampf(700.f * sh, 50.f, nyq) * inv_sr); fg1 = ms1_tanf(MS1_PI * ms1_clampf(1500.f * sh, 50.f, nyq) * inv_sr);
  }
  const float l1 = ms1_powf(tp->mixO1 / 127.f, cal->mixPow) * (tp->osc1Wave == 5 ? (S->dwgsUser[tp->dwgs & 63] ? S->dwgsG[tp->dwgs & 63] : db2lin(dwgs_gain_db(tp->dwgs))) : wave_gain(cal, tp->osc1Wave)), l2 = ms1_powf(tp->mixO2 / 127.f, cal->mixPow) * wave_gain(cal, tp->osc2Wave), lnNow = ms1_clampf(tp->mixNoise / 127.f + m[3], 0.f, 2.f);
  const int ring = tp->osc2Mod & 1, sync = tp->osc2Mod & 2;
  float oct = tp->fCut / 127.f * cal->cutoffOctMax + eg1 * ((tp->fEgInt < 0 ? -1.f : 1.f) * ms1_powf((float)(tp->fEgInt < 0 ? -tp->fEgInt : tp->fEgInt) / 63.f, cal->egIntPow)) * cal->egCutoffOct * ms1_maxf(0.15f, 1.f - cal->egHead * (float)tp->fCut * (1.f / 127.f))
            + kbd_law((float)tp->fKbd) * ((float)v->note + (float)tp->transpose - cal->kbdPivot) / 12.f * cal->kbdTrackOct
            + (tp->fVel < 0 ? -1.f : 1.f) * ms1_powf((float)(tp->fVel < 0 ? -tp->fVel : tp->fVel) * (1.f / 63.f), 0.55f) * (1.f - ms1_exp2f(-vel * 127.f * (1.f / 29.f) * 1.4427f)) * cal->velCutoffOct * (tp->fType == 1 ? 0.85f : 1.f) + m[4] * cal->patchCutoffOct;
  float fc = ms1_clampf(cal->cutoffMinHz * ms1_exp2f(oct), 20.f, nyq);
  float gA = 0, gB = 0, gS = 0, hrNow = 1.f, soInc = 0.f, soAmp = 0.f;
  const float lo24 = ms1_maxf(0.f, 1.f - (float)tp->fCut * (1.f / 32.f));   /* 1 at knob 0, 0 from knob 32 */
  if (tp->fType == 0) {   /* 4-pole ladder at the measured resonance-peak frequency; modulation octaves = everything except the knob */
    float modOct = oct - tp->fCut / 127.f * cal->cutoffOctMax;
    const float fRaw = cut_hz((float)tp->fCut) * ms1_exp2f(modOct + cal->lkSlope * tc->wLow * hump_low((float)tp->fCut)) * cal->lkFc * tc->lm;
    hrNow = db2lin(-hires_att_db(fRaw, (float)tp->fRes));
    if (tp->fRes >= 123) { const float kbOct = kbd_law((float)tp->fKbd) * ((float)v->note + (float)tp->transpose - cal->kbdPivot) / 12.f * cal->kbdTrackOct; const float fo = ms1_clampf(cut_hz((float)tp->fCut) * ms1_exp2f(modOct - SO_KBD_FIX * kbOct - SO_OFFS_OCT), 20.f, 0.45f * sr); soInc = fo * inv_sr; const float w = ((float)tp->fRes - 122.f) * (1.f / 5.f); soAmp = db2lin(selfosc_db(fo)) * 1.4142f * w * w; }
    gA = ms1_tanf(MS1_PI * ms1_clampf(soft_cap(fRaw, cal->cutSoft24), 20.f, ms1_minf(nyq, cal->cutCapHz)) * inv_sr); gB = gA;
  }
  else if (tp->fType >= 1) gS = ms1_tanf(MS1_PI * ms1_clampf((tp->fType == 1 ? soft_cap(cut_hz((float)tp->fCut) * ms1_exp2f(oct - tp->fCut / 127.f * cal->cutoffOctMax + cal->l12Oct * ms1_clampf(((float)tp->fCut - 28.f) * (1.f / 36.f), 0.f, 1.f)) * tc->mulS, cal->cutSoft12) : cut_hz((float)tp->fCut) * ms1_exp2f(oct - tp->fCut / 127.f * cal->cutoffOctMax + cal->l12Oct * ms1_clampf(((float)tp->fCut - 28.f) * (1.f / 36.f), 0.f, 1.f)) * tc->mulS), 20.f, ms1_minf(nyq, cal->cutCapHz)) * inv_sr);
  else gS = ms1_tanf(MS1_PI * ms1_clampf(fc * tc->mulS, 20.f, nyq) * inv_sr);
  if (!v->ctlInit) { v->ctlInit = 1; v->gPrev[0] = gA; v->gPrev[1] = gB; v->gPrev[2] = gS; v->lnPrev = lnNow; v->rgPrev = tc->resGain; v->gsPrev = tc->gainS; v->hrPrev = hrNow; }
  float gAc = v->gPrev[0], gBc = v->gPrev[1], gSc = v->gPrev[2], lnc = v->lnPrev;
  const float invn = 1.f / (float)n, dgA = (gA - gAc) * invn, dgB = (gB - gBc) * invn, dgS = (gS - gSc) * invn, dln = (lnNow - lnc) * invn;
  /* saw waveform modulation (measured on MS2000): saw + copy delayed by d periods, d = c1/254 + c2/254*LFO1 */
  float wd1 = (c1raw + c2 * lfo1) * (1.f / 254.f), wd0 = v->wfmPrev, dwd = (wd1 - wd0) / (float)n; 
  v->wfmPrev = wd1;
  v->gateEnv += ((v->gated ? 1.f : 0.f) - v->gateEnv) * (1.f - ms1_expf(-dt / 0.003f));
  float env = tp->ampGate ? v->gateEnv : eg2 * eg2;
  float vg = amp_vel_gain((float)tp->ampVel, vel);
  float kg = db2lin(0.55f * kbd_amt((float)tp->ampKbd, 1.73f) * (kbd * 60.f + (float)tp->transpose));   /* measured: about 0.55 dB per semitone at +-63, amount law ^1.73; follows the SOUNDING pitch (note + transpose) like the filter */
  float ag = amp_patch_gain(m[5] * 63.f);
  const float lvl = tp->ampLevel / 127.f; float ampNow = env * lvl * lvl * vg * kg * ag, ampPrev = v->ampPrev, dA = (ampNow - ampPrev) / (float)n;
  float glNow = tc->gl, grNow = tc->gr;
  if (tc->panPatched) {
    float pan = ms1_clampf(tp->pan / 63.f + m[6], -1.f, 1.f), pa = (pan + 1.f) * MS1_PI / 4.f;
    glNow = ms1_cosf(pa) * 1.4142f; grNow = ms1_sinf(pa) * 1.4142f;
  }
  float rgc = v->rgPrev, gsc = v->gsPrev, hrc = v->hrPrev;
  /* passband / high-resonance gain: constant over the block, so it is computed once here (it used to be evaluated per sample, two powf each) */
  const float passG = tp->fType == 0 ? ladder_extra(cal->lkGc, tc->resW, (float)tp->fCut) * db2lin(tc->wLow * lpf_pass_db(0, (float)tp->fCut) + cal->l24LoDb * lo24)
                    : (tp->fType == 1 ? ladder_extra(cal->l2Gc, tc->resW, (float)tp->fCut) * db2lin(tc->wLow * lpf_pass_db(1, (float)tp->fCut)) : 1.f);
  const float dhr = (hrNow - hrc) * invn;
  const float drg = (tc->resGain - rgc) * invn, dgsn = (tc->gainS - gsc) * invn;
  float glc = v->glPrev, grc = v->grPrev;   /* pan gains ramp across the block: a sequencer or patch pan step would otherwise click */
  const float dgl = (glNow - glc) * invn, dgr = (grNow - grc) * invn;
  const int16_t *dw = S->dwgs[v->part];
  const int two = tp->osc1Wave == 5 && S->dwgsUser[tp->dwgs & 63] && S->dwgsTwo[tp->dwgs & 63];   /* uploaded wave that spans two cycles of the note */
  const float dwScale = two ? (float)(MS1_DWGS_LEN / 2) : (float)MS1_DWGS_LEN;
  float z0 = v->ld[0], z1 = v->ld[1], z2 = v->ld[2], z3 = v->ld[3];   /* ladder state in registers for the block */
  for (int i = 0; i < n; i++) {
    gAc += dgA; gBc += dgB; gSc += dgS; lnc += dln; glc += dgl; grc += dgr; rgc += drg; gsc += dgsn; hrc += dhr;
    const float ln = lnc;
    v->ph1 += inc1; int wr = 0; float fr = 0.f;
    if (v->ph1 >= 1.f) { v->ph1 -= 1.f; wr = 1; fr = v->ph1 / inc1; v->cyc = two ? 1.f - v->cyc : 0.f; }
    float ph = v->ph1, o1 = 0.f;
    switch (tp->osc1Wave) {
      case 0: if (wd1 == 0.f && wd0 == 0.f) { o1 = 2.f * ph - 1.f - polyblep(ph, inc1); break; }
              { wd0 += dwd; float q = ph - wd0; q -= (float)(int)q; if (q < 0.f) q += 1.f;
                o1 = 0.5f * ((2.f * ph - 1.f - polyblep(ph, inc1)) + (2.f * q - 1.f - polyblep(q, inc1))); } break;
      case 1: { o1 = ph < width ? 1.f : -1.f; o1 += polyblep(ph, inc1); float p2 = ph - width; if (p2 < 0) p2 += 1.f; o1 -= polyblep(p2, inc1); o1 -= 2.f * width - 1.f; } break;   /* AC-coupled pulse: no DC offset when the width moves */
      case 2: o1 = 4.f * ms1_absf(ph - .5f) - 1.f; break;
      case 3: o1 = ms1_sinf_i(2.f * MS1_PI * (ph + v->fmI)); break;
      case 4: { float p = ph < 0.15f ? 1.f : -1.f; p += polyblep(ph, inc1); float q = ph - 0.15f; if (q < 0) q += 1.f; p -= polyblep(q, inc1);
                float b0, b1; svf_tick(&v->fm[0], p, fg0, fR, &b0); svf_tick(&v->fm[1], p, fg1, fR, &b1); o1 = (b0 + b1) * 0.6f; } break;
      case 5: { float x = (two ? ph + v->cyc : ph) * dwScale; int i0 = (int)x; float fa = x - (float)i0;
                o1 = ((float)dw[i0 & (MS1_DWGS_LEN - 1)] * (1.f - fa) + (float)dw[(i0 + 1) & (MS1_DWGS_LEN - 1)] * fa) * (1.f / 32768.f); } break;
      case 6: { v->nzA += NZ_A * (noise(S) - v->nzA); v->nzB += NZ_A * (v->nzA - v->nzB); o1 = v->nzB; } break;   /* measured: the MS2000 noise is rolled off above ~6 kHz (-10 dB at 9 kHz, -21 dB at 16 kHz) */
      default: o1 = 0.f;
    }
    if (sync && wr) v->ph2 = fr * inc2; else { v->ph2 += inc2; if (v->ph2 >= 1.f) v->ph2 -= 1.f; }
    float p2 = v->ph2, o2;
    if (tp->osc2Wave == 0) o2 = 2.f * p2 - 1.f - polyblep(p2, inc2);
    else if (tp->osc2Wave == 1) { o2 = p2 < .5f ? 1.f : -1.f; o2 += polyblep(p2, inc2); float q = p2 - .5f; if (q < 0) q += 1.f; o2 -= polyblep(q, inc2); }
    else o2 = 4.f * ms1_absf(p2 - .5f) - 1.f;
    v->osc2Prev = o2;
    if (tp->osc1Wave == 3 && sineDev > 0.f) { v->fmI += sineDev * o2; v->fmI -= (float)(int)v->fmI; }   /* frequency offset accumulates as phase */
    if (ring) o2 *= o1;
    float x = o1 * l1 + o2 * l2 + (ln > 0.f ? (v->nzC += NZ_A * (noise(S) - v->nzC), v->nzD += NZ_A * (v->nzC - v->nzD), v->nzD) * ln * MS1_NOISE_GAIN * tc->noiseG : 0.f);
    float y;
    if (tp->fType == 0) {
      const float G = gAc / (1.f + gAc), G2 = G * G, iG = 1.f - G, k = tc->lk + cal->l24LoK * lo24;
      const float Sf = G2 * G * iG * z0 + G2 * iG * z1 + G * iG * z2 + iG * z3;
      float u = (x - k * Sf) / (1.f + k * G2 * G2); u = 2.f * ms1_tanhf(0.5f * u);
      { float vv = (u - z0) * G; u = vv + z0; z0 = u + vv; vv = (u - z1) * G; u = vv + z1; z1 = u + vv; vv = (u - z2) * G; u = vv + z2; z2 = u + vv; vv = (u - z3) * G; u = vv + z3; z3 = u + vv; }
      y = u * rgc * hrc * passG;
      if (soAmp > 0.f) { v->soPh += soInc; v->soPh -= (float)(int)v->soPh; y += soAmp * ms1_sinf_i(2.f * MS1_PI * v->soPh); }   /* self-oscillation */
    } else {
      float bp, lp = svf_tick(&v->svf, x, gSc, tc->rS, &bp);
      y = (tp->fType == 1 ? lp * passG : (tp->fType == 2 ? bp * 2.f * tc->rS : x - 2.f * tc->rS * bp - lp)) * gsc;
    }
    ampPrev += dA; float o = y * ampPrev;
    if (tp->dist) o = ms1_tanhf(o * cal->distDrive) * cal->distOut;   /* after the amp EG, as on the MS2000: a decaying note stays saturated longer, so the tail keeps its level */
    L[i] += o * glc; R[i] += o * grc;
  }
  v->ld[0] = z0; v->ld[1] = z1; v->ld[2] = z2; v->ld[3] = z3;
  v->ampPrev = ampNow; v->gPrev[0] = gA; v->gPrev[1] = gB; v->gPrev[2] = gS; v->lnPrev = lnNow; v->glPrev = glNow; v->grPrev = grNow; v->rgPrev = tc->resGain; v->gsPrev = tc->gainS; v->hrPrev = hrNow;
  if (!v->gated && (tp->ampGate ? v->gateEnv < 1e-4f : v->eg2.st == E_IDLE)) v->active = 0;
}

static MS1_AUDIO_CODE void render_chunk(struct ms1_synth *S, float *L, float *R, int n) {
  const float dt = (float)n / S->sr;
  for (int p = 0; p < 2; p++) if (S->part[p].on) {
    build_effective(S, p, dt);
    struct ms1_part *pt = &S->part[p]; const struct ms1_timbre *tp = &S->eff[p];
    for (int k = 0; k < 2; k++) {
      const struct ms1_lfo *lp = k ? &tp->lfo2 : &tp->lfo1;
      pt->lfoPh[k] += lfo_hz(lp, 0, S->tempoExt > 0.f ? S->tempoExt : (float)S->prog.tempo, &S->cal) * dt;
      if (pt->lfoPh[k] >= 1.f) { pt->lfoPh[k] -= 1.f; pt->lfoSh[k] = noise(S); }
      pt->lfoVal[k] = lfo_shape(k, lp->wave, pt->lfoPh[k], pt->lfoSh[k]);
    }
  }
  for (int i = 0; i < MS1_VOICES; i++) if (S->v[i].active) render_voice(S, &S->v[i], n, L, R);
}

static MS1_AUDIO_CODE void set_midi(struct ms1_synth *s, int code, float v) {
  if ((int)(s->cal.midi1Src + 0.5f) == code) s->midi[0] = v;
  if ((int)(s->cal.midi2Src + 0.5f) == code) s->midi[1] = v;
}
static MS1_AUDIO_CODE void drain_events(struct ms1_synth *s) {
  ms1_apply_stage(s);
  uint32_t r = s->qr, w = MS1_LOAD(s->qw);
  while (r != w) {
    const struct ms1_event *e = &s->q[r];
    if (e->type == 0) { if (e->b) do_note_on(s, e->a, e->b); else do_note_off(s, e->a); }
    else if (e->type == 1) do_note_off(s, e->a);
    else if (e->type >= 3 && e->type <= 5 && !(MS1_LOAD(s->feat) & MS1_FEAT_CTL)) { }
    else if (e->type == 3) { s->bend = ((float)((e->a << 7) | e->b) - 8192.f) * (1.f / 8192.f); if (s->bend > 1.f) s->bend = 1.f; set_midi(s, 0, s->bend); }
    else if (e->type == 4) { float v = (float)e->b * (1.f / 127.f); if (e->a == 1) s->wheel = v; set_midi(s, 2 + e->a, v); }
    else if (e->type == 6 || e->type == 7) { if (s->prog.voiceMode != 3 && s->part[e->type - 6].on) { if (e->b) part_note_on(s, e->type - 6, e->a, e->b); else part_note_off(s, e->type - 6, e->a); } }
    else if (e->type == 8 || e->type == 9) { if (s->part[e->type - 8].on) part_note_off(s, e->type - 8, e->a); }
    else if (e->type >= 10 && e->type <= 12) {
      s->autoNote = 1;
      if (e->type == 12) { if (e->b) do_note_on(s, e->a, e->b); else do_note_off(s, e->a); }
      else if (s->prog.voiceMode != 3 && s->part[e->type - 10].on) { if (e->b) part_note_on(s, e->type - 10, e->a, e->b); else part_note_off(s, e->type - 10, e->a); }
      s->autoNote = 0;
    }
    else if (e->type == 13) { if (s->prog.voiceMode != 3) { if ((e->a == 0 || e->a == 2) && s->part[0].on) sync_timbre(s, 0); if ((e->a == 1 || e->a == 2) && s->part[1].on) sync_timbre(s, 1);
      if (e->a == 2) for (int k = 0; k < 2; k++) if (s->prog.t[k].seq.on && !s->prog.t[k].seq.keySync) { struct ms1_mseq *q = &s->ms[k]; q->pos = 0; q->t = 0.f; q->bt = 0.f; q->p0 = s->clkPulse; }   /* MIDI Start restarts free-running sequences too */ } }
    else if (e->type == 5) { s->pressure = (float)e->a * (1.f / 127.f); set_midi(s, 1, s->pressure); }
    else do_all_off(s);
    r = (r + 1) % MS1_QLEN;
  }
  MS1_STORE(s->qr, r);
}

MS1_AUDIO_CODE void ms1_render(struct ms1_synth *s, float *L, float *R, int n) {
  drain_events(s);
  for (int i = 0; i < n; i++) { L[i] = 0.f; R[i] = 0.f; __asm__ volatile("" ::: "memory"); }   /* barrier: keep the loop from becoming a libc memset call */
  for (int o = 0; o < n; o += MS1_CHUNK) { int c = n - o < MS1_CHUNK ? n - o : MS1_CHUNK; render_chunk(s, L + o, R + o, c); }
  {
    /* Headroom for chords: a summed chord drove the master tanh and the delay line into hard clipping (crackle).  Gain follows the number
     * of sounding voices, 1/sqrt(n): one voice keeps its calibrated level, four voices sit 6 dB lower.  It falls fast and recovers slowly. */
    static const float kPoly[5] MS1_AUDIO_DATA = { 1.f, 1.f, 1.f, 1.f, 1.f };
    int act = 0; for (int i = 0; i < MS1_VOICES; i++) if (s->v[i].active) act++;
    const float tgt = kPoly[act > 4 ? 4 : act];
    float g = s->polyG;
    if (g != 1.f || tgt != 1.f) for (int i = 0; i < n; i++) {   /* at gain 1 (the current table) the loop would change nothing */
      if (g > tgt) { g -= 0.01f; if (g < tgt) g = tgt; } else if (g < tgt) { g += 0.00015f; if (g > tgt) g = tgt; }
      L[i] *= g; R[i] *= g;
    }
    s->polyG = g;
  }
  if (s->feat & MS1_FEAT_FX) ms1_fx_process(&s->fx, L, R, n);
  for (int i = 0; i < n; i++) { L[i] = ms1_tanhf(L[i] * s->cal.masterGain); R[i] = ms1_tanhf(R[i] * s->cal.masterGain); }
}
MS1_AUDIO_CODE void ms1_render_q23(struct ms1_synth *s, int32_t *out, unsigned frames) {
  float L[128], R[128];
  if (frames > 128) frames = 128;
  ms1_render(s, L, R, (int)frames);
  for (unsigned i = 0; i < frames; i++) {
    /* Full-scale 24-bit output.  (An earlier build scaled by 1/2, a -6 dBFS ceiling copied from other projects; that made the FM-1 about 6 dB quieter than the MS2000.)
     * The master tanh already limits the signal below full scale, and the clamp keeps it inside the 24-bit range. */
    out[2 * i] = (int32_t)(ms1_clampf(L[i], -1.f, 0.9999999f) * 8388608.f);
    out[2 * i + 1] = (int32_t)(ms1_clampf(R[i], -1.f, 0.9999999f) * 8388608.f);
  }
}

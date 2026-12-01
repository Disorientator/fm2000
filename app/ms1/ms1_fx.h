/* MS-1 effects: Mod FX (chorus/flanger, ensemble, phaser) -> Delay -> EQ, as in the MS2000 signal flow.
 * Portable C11, no heap, no libc/libm on the audio path.  Parameter layout: Korg MS2000 MIDI
 * Implementation TABLE 1 (program bytes 19..29).  All curve constants are in struct ms1_fxcal and are
 * starting values to be tuned against recordings of a real MS2000. */
#ifndef MS1_FX_H
#define MS1_FX_H
#include <stdint.h>
#include "ms1_config.h"

#ifndef MS1_DELAY_LEN
#define MS1_DELAY_LEN 21504        /* samples per channel, 16-bit: 0.49 s at 44.1 kHz, or 0.97 s when the line runs at half rate */
#endif
#define MS1_MFX_LEN 2048           /* mod FX line, samples per channel (power of two) */

struct ms1_fxparam {
  uint8_t dlySync, dlyBase, dlyTime, dlyDepth, dlyType;     /* type: 0 stereo, 1 cross, 2 L/R */
  uint8_t mfxSpeed, mfxDepth, mfxType;                       /* type: 0 cho/flg, 1 ensemble, 2 phaser */
  uint8_t eqHiF, eqLoF; int8_t eqHiG, eqLoG;                 /* gains in dB, -12..+12 */
};
void ms1_fx_decode(const uint8_t *p254, struct ms1_fxparam *out);

struct ms1_fxcal {
  float enable;                                              /* 0 bypasses everything */
  float dlyMinMs, dlyMaxMs, dlyFbMax, dlyLevel, dlyDamp, dlyRatioLR;
  float mfxLfoMinHz, mfxLfoOct, mfxMix, chorusMs, chorusDepthMs, ensMs, ensDepthMs;
  float phLoHz, phHiHz, phFb;
  float chFloor, chPow, mixPow, chMix;                              /* chorus pitch-shift law (measured: the shift falls as depth rises): factor = chFloor - chPow*min(dn,0.6); wet mix = mfxMix*dn^mixPow */
};
void ms1_fxcal_defaults(struct ms1_fxcal *c);

struct ms1_biq { float b0, b1, b2, a1, a2, z1[2], z2[2]; };
struct ms1_fx {
  struct ms1_fxcal cal; struct ms1_fxparam p; float sr; volatile float tempo;
  uint8_t eqLo, eqHi, mfxOn, dlyOn;
  struct ms1_biq lo, hi;
  float mfxPh, mfxInc, mfxMix; uint32_t mw;
  float *mb[2];                    /* mod FX lines, MS1_MFX_LEN each (memory supplied by ms1_fx_attach) */
  float ap[2][6], phFbS[2];
  uint32_t rng;                    /* dither state for the 16-bit delay store */
  uint32_t dw; float dCur[2], dTgt[2], dFb, dWet, dDamp[2];
  uint8_t dHalf, dPhase; float dAcc[2], dPrevT[2], dF2;   /* half-rate mode for long delays; ping-pong gain */
  int16_t *db[2];                  /* delay lines, MS1_DELAY_LEN each */
};
#define MS1_FX_BYTES ((unsigned)(2 * MS1_MFX_LEN * 4 + 2 * MS1_DELAY_LEN * 2))
void ms1_fx_init(struct ms1_fx *f, float sampleRate);
/* Give the effects their delay memory (MS1_FX_BYTES, 4-byte aligned).  Without it the effects stay bypassed. */
void ms1_fx_attach(struct ms1_fx *f, void *mem, unsigned bytes);
/* Apply program parameters (audio side or while audio is stopped). Filter/LFO state is kept. */
MS1_AUDIO_CODE void ms1_fx_set(struct ms1_fx *f, const struct ms1_fxparam *p, uint16_t tempo);
MS1_AUDIO_CODE void ms1_fx_process(struct ms1_fx *f, float *L, float *R, int n);
#endif

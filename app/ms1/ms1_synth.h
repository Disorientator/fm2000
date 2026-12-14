/* MS-1 synth core: MS2000-style virtual analog engine in portable C11.
 * - no heap, no stdio, no libm/libc calls on the audio path (see ms1_math.h)
 * - control task calls ms1_stage_program/ms1_note_*; audio ISR calls ms1_render*
 *   (single producer / single consumer, lock-free)
 * - reads real MS2000 program bytes (Korg MIDI Implementation TABLE 1/2)
 * Not implemented yet: vocoder (out of scope), arpeggiator, motion sequencer,
 * real DWGS waveforms (placeholders). */
#ifndef MS1_SYNTH_H
#define MS1_SYNTH_H
#include <stddef.h>
#include <stdint.h>
#include "ms1_config.h"
#include "ms1_fx.h"

#define MS1_PROG_BYTES 254
#define MS1_NUM_PROGS 128
#define MS1_DWGS_LEN 256
#define MS1_USER_WAVES 1   /* DWGS waves uploaded from the owner's own unit (ms1_store.h); 0 builds without them */
#ifndef MS1_WAVES
#define MS1_WAVES 64
#define MS1_WAVE_MAXH 100
#define MS1_WAVE_PAYLOAD (3 + 2 * MS1_WAVE_MAXH)   /* 203 = 29 groups of 7 for the 7-bit packing; the last byte is spare */
#endif

/* ---- sysex bank access -------------------------------------------------------- */
/* Extract one 254-byte program from a 0x4C bank dump (prog 0..127) or a 0x40 single
 * dump.  Returns 1 on success, 0 on malformed input. */
int ms1_bank_extract(const uint8_t *syx, size_t len, int prog, uint8_t out[MS1_PROG_BYTES]);

/* ---- decoded parameters ------------------------------------------------------- */
struct ms1_eg { uint8_t a, d, s, r; };
struct ms1_lfo { uint8_t keySync, wave, freq, tempoSync, syncNote; };
struct ms1_patch { uint8_t src, dst; int8_t amt; };
struct ms1_timbre {
  uint8_t assign, trigMulti, prio, unisonDetune;          /* assign: 0 mono 1 poly 2 unison */
  int8_t tune, bend, transpose, vib;
  uint8_t osc1Wave, osc1c2, dwgs; int16_t osc1c1;                 /* saw pulse tri sin vox dwgs noise audioIn */
  uint8_t osc2Mod, osc2Wave; int8_t osc2Semi, osc2Tune;   /* mod: off ring sync ringsync */
  uint8_t porta, mixO1, mixO2, mixNoise;
  uint8_t fType, fCut, fRes; int8_t fEgInt, fVel, fKbd;   /* 24LPF 12LPF 12BPF 12HPF */
  uint8_t ampLevel; int8_t pan; uint8_t ampGate, dist; int8_t ampVel, ampKbd;
  struct ms1_eg eg1, eg2; struct ms1_lfo lfo1, lfo2; struct ms1_patch patch[4];
  struct ms1_seqp { uint8_t on, loop, res, last, type, keySync; struct { uint8_t knob, smooth; int8_t step[16]; } lane[3]; } seq;   /* motion sequence (TABLE 2 +52..107) */
};
struct ms1_program {
  char name[13];
  uint8_t voiceMode;       /* 0 single 1 split 2 layer 3 vocoder (unsupported) */
  uint8_t timbreVoice;     /* 0:1+3 1:2+2 2:3+1 */
  uint8_t splitPoint;
  uint16_t tempo;
  struct ms1_fxparam fx;   /* delay / mod FX / EQ settings (program bytes 19..29) */
  struct ms1_timbre t[2];
};
void ms1_decode_program(const uint8_t *p254, struct ms1_program *out);

/* ---- calibration ------------------------------------------------------------------
 * All curve constants fitted against recordings of an MS2000 VST (see tools/). */
struct ms1_calib {
  float cutoffMinHz, cutoffOctMax, egCutoffOct, kbdTrackOct, velCutoffOct, patchCutoffOct;
  float patchPitchSemis, osc2TuneSemis, patchLfoFreqOct;
  float atkMin, atkMax, decMin, decMax, egShape;
  float lfoMinHz, lfoOct, portaMax;
  float resKnot[6];
  float resQ[6], resM[6], resG[6], resN[6];   /* 24 dB LPF: two cascaded 2-pole sections */
  float s1Q[6], s1M[6], s1G[6];               /* 12 dB types */
  float bpM, hpM, bpG, hpG, sec1Rel;
  float masterGain;
  float egIntPow, patchAmpScale, eg1Shape, dec1Max;   /* EG1->cutoff intensity curve exponent; Amp patch scale */
  float vibSemis;                                      /* vibrato depth at wheel=1, Vibrato Int=63 (semitones) */
  float midi1Src, midi2Src;                            /* virtual-patch MIDI1/MIDI2 source: 0 pitch bend, 1 aftertouch, 2+n = CC#n */
  float lkK[6], lkG[6], lkM[6], lkFc, lkGc[2][7], l2M[6], l2Q[6], l2G[6], l2Gc[2][7], eg1T, bM[6], bQ[6], bG[6], hM[6], hQ[6], hG[6], kbdPivot, lkSlope, kbdPow, l24LoK, l24LoDb, ampSusPow, mixPow, sqrGainDb, triGainDb, cutCapHz, l12Oct, egHead, patchCutPow, patchCutLfoK, distDrive, distOut, cutSoft24, cutSoft12;                          /* LPF24 ladder: feedback k, makeup gain (dB) at resKnot[], cutoff scale */
};
void ms1_calib_defaults(struct ms1_calib *c);

/* ---- engine --------------------------------------------------------------------- */
struct ms1_env { float v, t, v0; uint8_t st; };
struct ms1_svf { float s1, s2; };
struct ms1_voice {
  uint8_t active, gated, note, vel, part; uint32_t age;
  float pitch, target, detune;
  struct ms1_env eg1, eg2;
  float ph1, cyc, ph2, gateEnv, ampPrev, osc2Prev, lastLfo2, wfmPrev, fmI, nzA, nzB, nzC, nzD;
  float ld[4]; float gPrev[3], lnPrev, glPrev, grPrev, rgPrev, gsPrev, hrPrev, soPh; uint8_t ctlInit;   /* previous block's filter coefficients and noise level, interpolated to avoid steps */
  float lfoPh[2], lfoSh[2];
  struct ms1_svf svf, sa, sb, fm[2];
};
struct ms1_part {
  int first, n; uint8_t on;
  uint8_t stack[16], stackVel[16]; int stackN;
  float lfoPh[2], lfoSh[2], lfoVal[2];
  float lastPitch;   /* pitch the part was last sounding at: portamento glides from it even after the previous note has ended */
};
/* Per-timbre values that only depend on the program (computed at stage time). */
struct ms1_tcache {
  float mulA, mulB, resGain, rA, lk, lm, resW;  /* 24 dB ladder: resGain, feedback lk */
  float mulS, gainS, rS;              /* 12 dB */
  float wLow;                         /* weight of the low-resonance cutoff-slope correction (1 at res 0, 0 from res 60) */
  float noiseG;                       /* mixer-noise gain: grows with resonance (the real filter rings far above linear when noise excites it) */
  float gl, gr; uint8_t panPatched;
};
struct ms1_mseq { float t; uint32_t pos; uint8_t running; float val[3]; float bt; uint32_t p0; };   /* bt / p0: beats played / pulse count at the sequence start (external clock lock) */
struct ms1_staged {
  struct ms1_program prog; struct ms1_tcache tc[2];
  int16_t dwgs[2][MS1_DWGS_LEN];
  uint8_t full;            /* 1: new program (reset voices), 0: parameter edit (keep voices) */
};
struct ms1_event { uint8_t type, a, b; };
#define MS1_QLEN 64

struct ms1_synth {
  struct ms1_calib cal; float sr;
  struct ms1_program prog; struct ms1_tcache tc[2]; int16_t dwgs[2][MS1_DWGS_LEN];
  float dwgsG[64]; uint8_t dwgsUser[64], dwgsTwo[64];   /* uploaded DWGS waves: level (linear) and flag per wave number */
  struct ms1_voice v[MS1_VOICES]; struct ms1_part part[2];
  uint32_t ageCtr, rng;
  struct ms1_fx fx;
  struct ms1_timbre eff[2]; struct ms1_tcache tcEff[2]; float effPitch[2], effOsc2[2]; struct ms1_mseq ms[2];   /* per-chunk effective timbres (motion sequence applied) */
  float bend, wheel, midi[2], pressure;
  float polyG;                 /* voice-count headroom gain, 1 for one voice, 0.5 for four */
  volatile uint32_t clkPulse; volatile uint8_t clkLock;   /* external clock pulse counter (control task) and "pulses are running" flag: the motion sequencer phase-locks to them */
  volatile float tempoExt;     /* external MIDI clock tempo in BPM, 0 = use the program's tempo (control task writes) */
  volatile float gPitch;       /* global master tune + transpose, semitones (control task writes) */
  volatile uint8_t feat;       /* MS1_FEAT_* mask, see ms1_config.h */                /* controller state (audio side) */
  struct ms1_staged stage; volatile uint8_t stageReady;
  uint8_t ctlRaw[MS1_PROG_BYTES], editDirty, haveProg;   /* control-side copy of the program bytes */
  struct ms1_event q[MS1_QLEN]; volatile uint32_t qw, qr;
  uint8_t autoNote;            /* audio side: the note being played was generated by the arpeggiator (does not restart LFO / motion-sequence key sync) */
};

void ms1_init(struct ms1_synth *s, float sampleRate);        /* before audio starts */
/* Control task.  Decode + precompute a program; the audio side swaps it in at the next
 * block.  Returns 0 queued, -1 unsupported (vocoder), -2 previous program still pending. */
float ms1_osc2_tune_preview(int t);   /* display only: OSC 2 tune (-63..63) in semitones */
extern int (*ms1_wave_hook)(unsigned n, uint8_t *payload);   /* set by the app: reads an uploaded wave (ms1_wave_read), 0 = found */
void ms1_dwgs_preview(int n, int16_t tab16[MS1_DWGS_LEN]);   /* display only: the DWGS table of program n (0..63) */
int ms1_stage_program(struct ms1_synth *s, const uint8_t p254[MS1_PROG_BYTES]);
/* Control task: change one byte of the current program (offset 0..253 as in the MS2000 program
 * dump: timbre 1 starts at 38, timbre 2 at 146).  Sounding notes keep playing.  Returns 0, or -2 when
 * the previous change has not been consumed yet (the edit is kept and retried by ms1_control_tick). */
int ms1_edit_byte(struct ms1_synth *s, unsigned offset, uint8_t value);
void ms1_control_tick(struct ms1_synth *s);          /* call periodically from the control task */
int ms1_seq_step(const struct ms1_synth *s, unsigned part);   /* playing step of the motion sequence, -1 when off */
const uint8_t *ms1_raw_program(const struct ms1_synth *s);
int ms1_seq_step(const struct ms1_synth *s, unsigned part);   /* playing step of the motion sequence, -1 when off */   /* current program bytes, for saving */
/* Swap the staged program in now (audio side, or host code while audio is stopped). */
MS1_AUDIO_CODE void ms1_apply_stage(struct ms1_synth *s);
/* Control task: queue events (return 0, or -1 when the queue is full). */
int ms1_note_on(struct ms1_synth *s, uint8_t note, uint8_t vel);
int ms1_note_off(struct ms1_synth *s, uint8_t note);
int ms1_all_notes_off(struct ms1_synth *s);
/* Controllers (control task): pitch bend 0..16383 (8192 = centre), control change, channel pressure. */
int ms1_pitch_bend(struct ms1_synth *s, unsigned value14);
int ms1_control_change(struct ms1_synth *s, uint8_t cc, uint8_t value);
int ms1_pressure(struct ms1_synth *s, uint8_t value);
#define MS1_FEAT_FX 1
#define MS1_FEAT_SEQ 2
#define MS1_FEAT_CTL 4
#define MS1_FEAT_ARP 8
void ms1_set_features(struct ms1_synth *s, uint8_t mask);
void ms1_set_global_pitch(struct ms1_synth *s, float semitones);
void ms1_clock_tick(struct ms1_synth *s, int running);   /* one external clock pulse (running = transport state); also call with 0 pulses to update the flag: use ms1_clock_lock() */
void ms1_clock_lock(struct ms1_synth *s, int on);
void ms1_set_tempo_ext(struct ms1_synth *s, float bpm);   /* 0 = back to the program tempo */   /* master tune / transpose */
uint8_t ms1_features(const struct ms1_synth *s);
/* Note on/off for one timbre only (part 0 or 1), bypassing split/layer routing.  Used by the arpeggiator. */
int ms1_note_on_part(struct ms1_synth *s, uint8_t note, uint8_t vel, unsigned part);
/* Arpeggiator: notes it generates do not restart the timbre key sync; the first physical key does (ms1_sync_timbre, part 0/1, 2 = both). */
int ms1_note_on_auto(struct ms1_synth *s, uint8_t note, uint8_t vel, int part);   /* part 0/1, or 2 = all timbres as ms1_note_on */
int ms1_sync_timbre(struct ms1_synth *s, unsigned part);
int ms1_note_off_part(struct ms1_synth *s, uint8_t note, unsigned part);
/* Audio side: render n frames of float stereo (any n). */
MS1_AUDIO_CODE void ms1_render(struct ms1_synth *s, float *L, float *R, int n);
/* Audio side: render `frames` (<= 128) interleaved stereo frames as signed Q23. */
MS1_AUDIO_CODE void ms1_render_q23(struct ms1_synth *s, int32_t *out, unsigned frames);
const struct ms1_program *ms1_program(const struct ms1_synth *s);
#endif

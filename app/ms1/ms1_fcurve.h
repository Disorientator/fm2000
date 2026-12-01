/* Nominal filter response for the FILTER page graph (display only; the audio filter is separate). */
#ifndef MS1_FCURVE_H
#define MS1_FCURVE_H
float fcurve_cut_hz(float knob);                                   /* cutoff knob 0..127 -> resonance-peak frequency, Hz (same table as the synth) */
float fcurve_db(int type, float fc_hz, float res, float f_hz);     /* type 0 LPF24, 1 LPF12, 2 BPF, 3 HPF; res knob 0..127; magnitude in dB */
#endif

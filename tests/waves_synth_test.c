/* DWGS user waves, synth side: an uploaded wave builds a table from its harmonics, plays at the level its measured RMS says, and a program without one is untouched.
 *   gcc -O2 -w -DFM1_HOST_TEST -I app/ms1 -I sdk/include tests/waves_synth_test.c app/ms1/ms1_synth.c app/ms1/ms1_fx.c -lm -o waves_synth_test
 *   ./waves_synth_test <MS2000 bank .syx>      (any program is used as a template: only the oscillator, mixer, filter and amp bytes are set)          */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdint.h>
#include "ms1_synth.h"
static uint8_t syx[40000]; static struct ms1_synth S; static float L[64], R[64];
static int fails;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static uint8_t wave_pl[MS1_WAVE_PAYLOAD]; static int wave_n = -1, hook_calls;
static int hook(unsigned n, uint8_t *pl) { ++hook_calls; if ((int)n != wave_n) return -1; memcpy(pl, wave_pl, MS1_WAVE_PAYLOAD); return 0; }
static void unpack(const uint8_t *in, size_t n, uint8_t *out, size_t *on) { *on = 0; for (size_t i = 0; i + 1 < n; i += 8) { for (size_t j = 1; j < 8 && i + j < n; ++j) out[(*on)++] = (uint8_t)((in[i + j] & 127) | (((in[i] >> (j - 1)) & 1) << 7)); } }
static size_t load_bank(const char *path, uint8_t progs[][254]) {
  FILE *f = fopen(path, "rb"); if (!f) return 0; size_t n = fread(syx, 1, sizeof syx, f); fclose(f);
  size_t np = 0; /* 128-program dump (0x4C): F0 42 3g 58 4C, 7-bit packed */
  if (n > 5 && syx[4] == 0x4C) { uint8_t raw[40000]; size_t rn; unpack(syx + 5, n - 6, raw, &rn); for (size_t i = 0; i + 254 <= rn && np < 128; i += 254) memcpy(progs[np++], raw + i, 254); }
  return np;
}
static double render_rms(int blocks, int note) {
  ms1_note_on(&S, note, 100); double e = 0; long c = 0;
  for (int b = 0; b < blocks; ++b) { ms1_render(&S, L, R, 64); if (b > blocks / 2) for (int i = 0; i < 64; ++i) { e += (double)L[i] * L[i]; ++c; } }
  ms1_all_notes_off(&S); for (int b = 0; b < 400; ++b) ms1_render(&S, L, R, 64);
  return sqrt(e / (double)c);
}
static void prep(uint8_t *p, int wave, int dwgs) {   /* single timbre, one oscillator, open filter, no key tracking or modulation */
  uint8_t *t = p + 38; p[21] = 0; p[24] = 0; p[27] = 64; p[29] = 64;
  t[5] = 64; t[7] = (uint8_t)wave; t[10] = (uint8_t)dwgs; t[16] = 127; t[17] = 0; t[18] = 0; t[19] = 1; t[20] = 127; t[21] = 0; t[22] = 64; t[23] = 64; t[24] = 64; t[29] = 64;
  for (int i = 0; i < 4; ++i) t[45 + 2 * i] = 64;
}
static double play(uint8_t *p, int note) { ms1_init(&S, 44118.f); if (ms1_stage_program(&S, p) != 0) return -1; for (int b = 0; b < 4; ++b) ms1_render(&S, L, R, 64); return render_rms(1500, note); }
int main(int argc, char **argv) {
  static uint8_t progs[128][254]; if (argc < 2 || load_bank(argv[1], progs) < 1) { printf("usage: waves_synth_test bank.syx\n"); return 2; }
  uint8_t p[254]; memcpy(p, progs[0], 254);
  /* 1. no hook, no wave: the placeholder as before */
  prep(p, 5, 7); ms1_wave_hook = 0; double r_ph = play(p, 60); CHECK(r_ph > 1e-3, "placeholder plays (%f)", r_ph);
  /* 2. hook installed but the wave is absent: the same sound, bit for bit in level */
  ms1_wave_hook = hook; wave_n = 9; hook_calls = 0; double r_ph2 = play(p, 60); CHECK(hook_calls > 0, "the hook is asked for the wave"); CHECK(r_ph2 == r_ph, "absent wave: same level as the placeholder (%.9f vs %.9f)", r_ph2, r_ph);
  /* 3. a saw built from 1/k harmonics, level 0 dB: plays like the saw oscillator */
  memset(wave_pl, 0, sizeof wave_pl); wave_pl[0] = 0; wave_pl[1] = 60;
  for (int k = 1; k <= 60; ++k) { double a = 1.0 / k; int code = (int)lround(255 + 20.0 * log10(a) / 0.4); wave_pl[1 + k] = (uint8_t)code; wave_pl[1 + MS1_WAVE_MAXH + k] = 128; }   /* saw: -sin; phase 128 = pi */
  wave_n = 7; hook_calls = 0; double r_u = play(p, 60);
  uint8_t ps[254]; memcpy(ps, p, 254); prep(ps, 0, 0); double r_saw = play(ps, 60);
  printf("user saw wave %.5f | saw oscillator %.5f | ratio %.3f dB\n", r_u, r_saw, 20 * log10(r_u / r_saw));
  CHECK(fabs(20 * log10(r_u / r_saw)) < 1.0, "a measured 0 dB saw plays at the saw level");
  /* 4. the level byte: +6 dB (24 steps of 0.25 dB) doubles the level */
  wave_pl[0] = 24; double r_u6 = play(p, 60); CHECK(fabs(20 * log10(r_u6 / r_u) - 6.0) < 0.3, "+6 dB level byte (%.2f dB)", 20 * log10(r_u6 / r_u));
  wave_pl[0] = (uint8_t)(int8_t)-24; double r_um6 = play(p, 60); CHECK(fabs(20 * log10(r_um6 / r_u) + 6.0) < 0.3, "-6 dB level byte (%.2f dB)", 20 * log10(r_um6 / r_u)); wave_pl[0] = 0;
  /* 5. a different wave number is not affected */
  uint8_t pq[254]; memcpy(pq, p, 254); prep(pq, 5, 8); double r_o = play(pq, 60); uint8_t pz[254]; memcpy(pz, p, 254); prep(pz, 5, 8); wave_n = -1; double r_o2 = play(pz, 60); CHECK(r_o == r_o2, "wave 8 stays the placeholder"); wave_n = 7;
  /* 6. a pure sine wave at +0 dB: RMS equals the saw's (the level is RMS-referenced) */
  memset(wave_pl, 0, sizeof wave_pl); wave_pl[1] = 1; wave_pl[2] = 255; wave_pl[1 + MS1_WAVE_MAXH + 1] = 0;
  double r_s = play(p, 60); printf("user sine %.5f | saw %.5f | %.2f dB\n", r_s, r_saw, 20 * log10(r_s / r_saw)); CHECK(fabs(20 * log10(r_s / r_saw)) < 1.0, "a sine at 0 dB has the saw's RMS");
  /* 7. the preview shows the table the audio uses */
  int16_t tab[MS1_DWGS_LEN]; ms1_dwgs_preview(7, tab); int mx = 0; for (int i = 0; i < MS1_DWGS_LEN; ++i) if (abs(tab[i]) > mx) mx = abs(tab[i]);
  CHECK(mx >= 31990 && mx <= 32000, "preview peak %d", mx);
  { double e = 0; for (int i = 0; i < MS1_DWGS_LEN; ++i) e += (double)tab[i] * tab[i]; double dev = 0; for (int i = 0; i < MS1_DWGS_LEN; ++i) { double ex = 32000.0 * sin(2 * M_PI * i / MS1_DWGS_LEN); dev += (tab[i] - ex) * (tab[i] - ex); } CHECK(sqrt(dev / e) < 0.01, "sine table accurate (%.4f)", sqrt(dev / e)); }
  printf(fails ? "FAILED (%d)\n" : "waves_synth_test OK\n", fails);
  return fails != 0;
}

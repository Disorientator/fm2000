/* Audio regression test: renders every program of a bank in three playing scenarios (a chord; eight notes with bend, mod wheel, pressure, clock and
 * sustain; legato notes with clock) and compares a hash of the audio with the stored list.  Any change to the audio code that moves a single sample
 * makes it fail, so speed and size work on the synth can be proved to leave the sound alone.
 *   gcc -O2 -w -DFM1_HOST_TEST -I app/ms1 -I sdk/include tests/audio_golden.c app/ms1/ms1_synth.c app/ms1/ms1_fx.c -lm -o audio_golden
 *   ./audio_golden factory/FM2000-Presets.syx tests/audio_golden_fm2000.txt          (compare)
 *   ./audio_golden factory/FM2000-Presets.syx tests/audio_golden_fm2000.txt --write  (new list, only after a change of sound that is meant)
 * The bank is a file of 64 single-program dumps of 297 bytes each (as factory/*.syx); a 128-program dump from an MS2000 works too. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#ifdef __SSE__
#include <xmmintrin.h>
#endif
#include "ms1_synth.h"
static uint8_t syx[40000]; static struct ms1_synth S; static float L[64], R[64]; static uint64_t h;
static void mix(void) { const uint8_t *p = (const uint8_t *)L; for (unsigned i = 0; i < sizeof L; ++i) { h ^= p[i]; h *= 1099511628211ULL; } p = (const uint8_t *)R; for (unsigned i = 0; i < sizeof R; ++i) { h ^= p[i]; h *= 1099511628211ULL; } }
static void blocks(int n) { for (int i = 0; i < n; ++i) { ms1_render(&S, L, R, 64); mix(); } }
static int load(const uint8_t *prog) { ms1_init(&S, 44118.f); if (ms1_stage_program(&S, prog) != 0) return 0; blocks(2); return 1; }
static void scen1(void) { static const uint8_t nn[4] = {48, 52, 55, 60}; for (int k = 0; k < 4; ++k) ms1_note_on(&S, nn[k], 100); blocks(700); for (int k = 0; k < 4; ++k) ms1_note_off(&S, nn[k]); blocks(300); }
static void scen2(void) {
  static const uint8_t nn[8] = {36, 43, 55, 67, 72, 79, 31, 84}; static const uint8_t vv[8] = {20, 127, 64, 90, 40, 110, 1, 100};
  for (int k = 0; k < 8; ++k) { ms1_note_on(&S, nn[k], vv[k]); ms1_pitch_bend(&S, 8192 + (k - 4) * 1500); ms1_control_change(&S, 1, (uint8_t)(k * 17)); ms1_pressure(&S, (uint8_t)(k * 15)); ms1_clock_tick(&S, 1); blocks(60); if (k & 1) ms1_note_off(&S, nn[k - 1]); }
  ms1_control_change(&S, 64, 127); blocks(200); ms1_all_notes_off(&S); blocks(200);
}
static void scen3(void) { ms1_note_on(&S, 40, 90); blocks(100); ms1_note_on(&S, 52, 90); blocks(100); ms1_note_off(&S, 40); blocks(100); ms1_note_on(&S, 64, 127); for (int i = 0; i < 24; ++i) { ms1_clock_tick(&S, 1); blocks(16); } ms1_note_off(&S, 52); ms1_note_off(&S, 64); blocks(300); }
int main(int argc, char **argv) {
  if (argc < 3) { fprintf(stderr, "usage: audio_golden bank.syx list.txt [--write]\n"); return 2; }
#ifdef __SSE__
  _mm_setcsr(_mm_getcsr() | 0x8040);   /* flush denormals to zero, so the result does not depend on the CPU's denormal speed */
#endif
  FILE *fp = fopen(argv[1], "rb"); if (!fp) { perror(argv[1]); return 2; } size_t n = fread(syx, 1, sizeof syx, fp); fclose(fp);
  const int write = argc > 3 && !strcmp(argv[3], "--write");
  FILE *want = write ? fopen(argv[2], "w") : fopen(argv[2], "r"); if (!want) { perror(argv[2]); return 2; }
  const int single = n >= 5 && syx[4] == 0x40, cnt = single ? (int)(n / 297) : 128; int bad = 0, seen = 0;
  for (int i = 0; i < cnt; ++i) {
    uint8_t prog[254]; if (single ? !ms1_bank_extract(syx + (size_t)i * 297, 297, 0, prog) : !ms1_bank_extract(syx, n, i, prog)) continue;
    for (int sc = 1; sc <= 3; ++sc) {
      if (!load(prog)) break; h = 1469598103934665603ULL;
      if (sc == 1) scen1(); else if (sc == 2) scen2(); else scen3();
      if (write) fprintf(want, "%03d %d %016llx\n", i, sc, (unsigned long long)h);
      else { int a, b; unsigned long long x; if (fscanf(want, "%d %d %llx", &a, &b, &x) != 3 || a != i || b != sc || x != (unsigned long long)h) { if (bad++ < 5) printf("DIFFERENT: program %d scenario %d\n", i, sc); } }
      ++seen;
    }
  }
  fclose(want);
  if (write) { printf("wrote %d hashes\n", seen); return 0; }
  printf(bad ? "audio differs in %d of %d renders\n" : "audio identical in all %d renders\n", bad ? bad : seen, seen); return bad != 0;
}

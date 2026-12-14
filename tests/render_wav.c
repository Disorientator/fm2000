/* Host renderer for A/B listening tests: bank file + program number -> 32-bit float stereo WAV, through the real device synth AND effects.
 *   gcc -O2 -w -DFM1_HOST_TEST -I app/ms1 -I sdk/include tests/render_wav.c app/ms1/ms1_synth.c app/ms1/ms1_fx.c -lm -o render_wav
 *   ./render_wav bank.syx 7 out.wav [--notes 60,64,67] [--hold 3] [--tail 2] [--vel 100] [--sr 48000] [--fx 0|1] [--lead 0.5]
 * program = 1..128 (A01 = 1).  --fx 0 switches delay / mod FX / EQ off.  MIDI note 60 = C3 on the unit's keyboard (the MS2000 convention). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#ifdef __SSE__
#include <xmmintrin.h>
#endif
#include "ms1_synth.h"
static uint8_t syx[1 << 17]; static struct ms1_synth S;
static uint8_t wavesBin[64 * MS1_WAVE_PAYLOAD]; static int wavesLoaded;   /* --waves FILE: 64 x MS1_WAVE_PAYLOAD bytes, as the wave upload would store them */
static int host_wave_hook(unsigned n, uint8_t *pl) { if (!wavesLoaded || n >= 64 || !wavesBin[n * MS1_WAVE_PAYLOAD + 1]) return -1; memcpy(pl, wavesBin + n * MS1_WAVE_PAYLOAD, MS1_WAVE_PAYLOAD); return 0; }
static void w32(FILE *f, uint32_t v) { fwrite(&v, 4, 1, f); } static void w16(FILE *f, uint16_t v) { fwrite(&v, 2, 1, f); }
int main(int argc, char **argv) {
  if (argc < 4) { fprintf(stderr, "usage: render_wav bank.syx program out.wav [--notes 60,64] [--hold S] [--tail S] [--vel V] [--sr HZ] [--fx 0|1] [--lead S] [--stagger S] [--midi1 0..1] [--midi2 0..1]\n"); return 2; }
#ifdef __SSE__
  _mm_setcsr(_mm_getcsr() | 0x8040);
#endif
  FILE *fp = fopen(argv[1], "rb"); if (!fp) { perror(argv[1]); return 2; } size_t n = fread(syx, 1, sizeof syx, fp); fclose(fp);
  int prog = atoi(argv[2]) - 1, vel = 100, fx = 1; float midi1 = -1.f, midi2 = -1.f, hold = 3.f, tail = 2.f, lead = 0.5f, sr = 48000.f, stagger = 0.f; int notes[16], nn = 0;
  for (int i = 4; i + 1 < argc; i += 2) {
    if (!strcmp(argv[i], "--waves")) { FILE *wf = fopen(argv[i + 1], "rb"); if (!wf) { perror(argv[i + 1]); return 2; } fread(wavesBin, 1, sizeof wavesBin, wf); fclose(wf); wavesLoaded = 1; ms1_wave_hook = host_wave_hook; }
    else if (!strcmp(argv[i], "--notes")) { char *s = argv[i + 1]; while (*s && nn < 16) { notes[nn++] = (int)strtol(s, &s, 10); if (*s == ',') s++; } }
    else if (!strcmp(argv[i], "--hold")) hold = (float)atof(argv[i + 1]); else if (!strcmp(argv[i], "--tail")) tail = (float)atof(argv[i + 1]);
    else if (!strcmp(argv[i], "--vel")) vel = atoi(argv[i + 1]); else if (!strcmp(argv[i], "--sr")) sr = (float)atof(argv[i + 1]);
    else if (!strcmp(argv[i], "--stagger")) stagger = (float)atof(argv[i + 1]); else if (!strcmp(argv[i], "--fx")) fx = atoi(argv[i + 1]); else if (!strcmp(argv[i], "--midi2")) midi2 = (float)atof(argv[i + 1]); else if (!strcmp(argv[i], "--midi1")) midi1 = (float)atof(argv[i + 1]); else if (!strcmp(argv[i], "--lead")) lead = (float)atof(argv[i + 1]);
  }
  if (!nn) notes[nn++] = 60;
  uint8_t pb[MS1_PROG_BYTES]; if (!ms1_bank_extract(syx, n, prog, pb)) { fprintf(stderr, "bad bank or program number\n"); return 1; }
  ms1_init(&S, sr); if (ms1_stage_program(&S, pb) != 0) { fprintf(stderr, "this program is not supported (vocoder?)\n"); return 1; }
  ms1_apply_stage(&S); if (midi1 >= 0) S.midi[0] = midi1; if (midi2 >= 0) S.midi[1] = midi2; if (!fx) S.feat &= ~MS1_FEAT_FX;
  int a = (int)(lead * sr), b = (int)(hold * sr), c = (int)(tail * sr), total = a + b + c; float *L = calloc(total, 4), *R = calloc(total, 4);
  for (int off = 0; off < total; off += 64) {
    for (int k = 0; k < nn; ++k) { const int ton = a + (int)(k * stagger * sr); if (ton >= off && ton < off + 64) ms1_note_on(&S, (uint8_t)notes[k], (uint8_t)vel); }
    if (off == a + b) for (int k = 0; k < nn; ++k) ms1_note_off(&S, (uint8_t)notes[k]);
    int m = total - off < 64 ? total - off : 64; ms1_render(&S, L + off, R + off, m);
  }
  FILE *w = fopen(argv[3], "wb"); if (!w) { perror(argv[3]); return 2; } uint32_t db = (uint32_t)total * 8;
  fwrite("RIFF", 1, 4, w); w32(w, 36 + db); fwrite("WAVEfmt ", 1, 8, w); w32(w, 16); w16(w, 3); w16(w, 2); w32(w, (uint32_t)sr); w32(w, (uint32_t)sr * 8); w16(w, 8); w16(w, 32); fwrite("data", 1, 4, w); w32(w, db);
  for (int i = 0; i < total; ++i) { fwrite(&L[i], 4, 1, w); fwrite(&R[i], 4, 1, w); } fclose(w);
  fprintf(stderr, "%s: %d samples at %.0f Hz\n", ms1_program(&S)->name, total, sr); return 0;
}

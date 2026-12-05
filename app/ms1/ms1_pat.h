/* MS-1 pattern player: a note pattern of up to 64 steps for auditioning a patch without holding keys.  Runs in the control task (called from ms1_app_poll),
 * sixteenth-note steps at its own tempo, plays through the same key path as the panel keys.  Not stored with programs: the working pattern is saved on its own (see ms1_store).
 * Header-only so it can be tested on the host. */
#ifndef MS1_PAT_H
#define MS1_PAT_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#define MS1_PAT_MAX 64
#define MS1_PAT_POLY 4   /* notes that can sound at once (the synth has 4 voices) */
struct ms1_pat {
  uint8_t note[MS1_PAT_MAX], len[MS1_PAT_MAX];        /* MIDI note per step, 0 = rest; length in steps of the note starting there (use ms1_pat_len()) */
  int8_t off[MS1_PAT_MAX];                            /* nudge of the note in 1/8 step, -4 (half a step early) .. +4 (half a step late) */
  uint8_t steps, gate; uint16_t tempo;   /* pattern length 1..64, gate 5..100 % of a step, BPM 40..240 */
  uint8_t run, next, nq, fin; int8_t play;    /* running; next step to start; entries in q[]; the song ended (notes ring out, then it stops); step started last (-1 none) */
  struct { uint8_t n; uint32_t on, offAt; } snd[MS1_PAT_POLY];   /* the notes sounding now (n = 0: free), their start and end times in ms */
  struct { uint8_t n, l; uint32_t at; } q[MS1_PAT_POLY];         /* notes scheduled to start (the next step is queued one step ahead so that it can start early) */
  uint32_t nextOn; uint16_t frac;   /* ms time of the next step on the grid; frac = 1/256 ms carry so odd tempos do not drift */
};
static inline void ms1_pat_blank(struct ms1_pat *p) {   /* the stored part of a pattern, empty: 16 steps (of up to 64), no notes, 120 BPM; the player state is not touched */
  uint8_t *b = (uint8_t *)p; for (unsigned i = 0; i < 3 * MS1_PAT_MAX; i++) b[i] = 0;
  for (unsigned i = 0; i < MS1_PAT_MAX; i++) p->len[i] = 1;
  p->steps = 16; p->tempo = 120;
}
static inline void ms1_pat_init(struct ms1_pat *p) {   /* an empty pattern, nothing playing */
  uint8_t *b = (uint8_t *)p; for (unsigned i = 0; i < sizeof *p; i++) b[i] = 0;
  ms1_pat_blank(p); p->gate = 60; p->play = -1;
}
static inline void ms1_pat_copy_data(struct ms1_pat *d, const struct ms1_pat *s) { memcpy(d, s, 3 * MS1_PAT_MAX); d->steps = s->steps; d->tempo = s->tempo; }   /* notes, lengths, nudges, steps, tempo (not the player state) */
/* The part of a pattern that is stored (200 bytes): steps, tempo (2), format (1), then note[64], len[64] and off[64] as one block, 4 reserved.
 * Format 1 (note[64] and len[64], 136 bytes) and format 0 (16 steps, note[16] and len[16], 40 bytes) still load: their lengths are cut at the next note as they always were,
 * so older patterns sound as before.  The record is CRC-protected by the store, so only the steps, the tempo and the nudges are range-checked here. */
#define MS1_PAT_BYTES 200
typedef char ms1_pat_layout_check[offsetof(struct ms1_pat, len) == MS1_PAT_MAX && offsetof(struct ms1_pat, off) == 2 * MS1_PAT_MAX ? 1 : -1];   /* note[], len[] and off[] sit next to each other */
static __attribute__((unused, noinline)) void ms1_pat_pack(const struct ms1_pat *p, uint8_t o[MS1_PAT_BYTES]) {
  memset(o, 0, MS1_PAT_BYTES);
  o[0] = p->steps; o[1] = (uint8_t)p->tempo; o[2] = (uint8_t)(p->tempo >> 8); o[3] = 2;
  memcpy(o + 4, (const uint8_t *)p, 3 * MS1_PAT_MAX);   /* note[], len[], off[] as one block (the layout check above) */
}
/* Loads a stored pattern; 0 = ok, -1 = the data is not a valid pattern (p is left as it was). */
static __attribute__((unused, noinline)) int ms1_pat_unpack(struct ms1_pat *p, const uint8_t in[MS1_PAT_BYTES]) {
  const unsigned t = (unsigned)in[1] | ((unsigned)in[2] << 8), ver = in[3];
  if (in[0] < 1 || in[0] > (ver ? MS1_PAT_MAX : 16) || ver > 2 || t < 40 || t > 240) return -1;
  p->steps = in[0]; p->tempo = (uint16_t)t;
  uint8_t *b = (uint8_t *)p;
  memset(b, 0, MS1_PAT_MAX); memset(b + MS1_PAT_MAX, 1, MS1_PAT_MAX); memset(b + 2 * MS1_PAT_MAX, 0, MS1_PAT_MAX);
  if (ver == 0) { memcpy(b, in + 4, 16); memcpy(b + MS1_PAT_MAX, in + 20, 16); }
  else memcpy(b, in + 4, (ver == 1 ? 2 : 3) * MS1_PAT_MAX);
  if (ver < 2) for (unsigned i = 0; i < p->steps; i++) if (p->note[i]) {   /* the old rule: a note ends where the next one starts */
    unsigned m = 1; while (i + m < p->steps && !p->note[i + m]) m++;
    if (p->len[i] > m) p->len[i] = (uint8_t)m;
  }
  for (unsigned i = 0; i < MS1_PAT_MAX; i++) if (p->off[i] < -4 || p->off[i] > 4) p->off[i] = 0;
  return 0;
}
/* The length of a note in steps: it may run past the next note (that is what makes notes overlap) but not past one pass of the pattern. */
static inline unsigned ms1_pat_len(const struct ms1_pat *p, unsigned i) { const unsigned l = p->len[i & (MS1_PAT_MAX - 1)] ? p->len[i & (MS1_PAT_MAX - 1)] : 1U; return l > p->steps ? p->steps : l; }
/* note(n, v): v = 100 note on, 0 note off */
typedef void (*ms1_pat_note_fn)(unsigned n, unsigned v);
static inline unsigned ms1_pat_sounding(const struct ms1_pat *p) { unsigned c = 0; for (unsigned s = 0; s < MS1_PAT_POLY; s++) c += p->snd[s].n != 0; return c; }
static inline void ms1_pat_forget(struct ms1_pat *p) { for (unsigned s = 0; s < MS1_PAT_POLY; s++) p->snd[s].n = 0; }   /* the notes were silenced elsewhere */
static inline void ms1_pat_release(struct ms1_pat *p, ms1_pat_note_fn note) { for (unsigned s = 0; s < MS1_PAT_POLY; s++) if (p->snd[s].n) { note(p->snd[s].n, 0); p->snd[s].n = 0; } }
static inline void ms1_pat_stop(struct ms1_pat *p, ms1_pat_note_fn note) { ms1_pat_release(p, note); p->run = 0; p->play = -1; p->nq = 0; p->fin = 0; }
static inline uint32_t ms1_pat_stepq(const struct ms1_pat *p) { return 3840000u / (p->tempo < 40 ? 40u : p->tempo > 240 ? 240u : p->tempo); }   /* a sixteenth in 1/256 ms */
/* Queues the note of step i, whose grid time is `grid`, shifted by its nudge. */
static inline void ms1_pat_queue(struct ms1_pat *p, unsigned i, uint32_t grid, uint32_t stepMs) {
  const unsigned n = p->note[i & (MS1_PAT_MAX - 1)];
  if (!n || p->nq >= MS1_PAT_POLY) return;
  p->q[p->nq].n = (uint8_t)n; p->q[p->nq].l = (uint8_t)ms1_pat_len(p, i);
  p->q[p->nq].at = grid + (uint32_t)((int32_t)p->off[i & (MS1_PAT_MAX - 1)] * (int32_t)stepMs / 8); p->nq++;
}
static inline void ms1_pat_start(struct ms1_pat *p, uint32_t now) {
  p->run = 1; p->next = 0; p->nextOn = now; p->frac = 0; p->play = -1; p->nq = 0; p->fin = 0;
  ms1_pat_queue(p, 0, now, ms1_pat_stepq(p) >> 8);
  if (p->nq && (int32_t)(p->q[0].at - now) < 0) p->q[0].at = now;   /* a first note nudged early starts at once */
}
static inline void ms1_pat_fire(struct ms1_pat *p, ms1_pat_note_fn note, unsigned n, unsigned l, uint32_t at, uint32_t stepMs) {
  int s = -1;
  for (unsigned k = 0; k < MS1_PAT_POLY; k++) if (p->snd[k].n == n) s = (int)k;   /* the same note again: it is released first */
  if (s < 0) for (unsigned k = 0; k < MS1_PAT_POLY && s < 0; k++) if (!p->snd[k].n) s = (int)k;
  if (s < 0) { s = 0; for (unsigned k = 1; k < MS1_PAT_POLY; k++) if ((int32_t)(p->snd[k].on - p->snd[s].on) < 0) s = (int)k; }   /* all busy: the oldest is cut */
  if (p->snd[s].n) note(p->snd[s].n, 0);
  note(n, 100);
  p->snd[s].n = (uint8_t)n; p->snd[s].on = at;
  p->snd[s].offAt = at + (l - 1U) * stepMs + stepMs * (p->gate > 100 ? 100u : p->gate) / 100u;   /* the gate shortens the last step only */
}
/* wrap(p) is called when a pass of the pattern ends (the last step has just started), before the first step of the next pass is queued: a song replaces the pattern data there or sets p->fin to end. */
typedef void (*ms1_pat_wrap_fn)(struct ms1_pat *p);
static inline void ms1_pat_tick_w(struct ms1_pat *p, uint32_t now, ms1_pat_note_fn note, ms1_pat_wrap_fn wrap) {
  if (!p->run) return;
  const uint32_t stepQ = ms1_pat_stepq(p), stepMs = stepQ >> 8;
  for (unsigned s = 0; s < MS1_PAT_POLY; s++) if (p->snd[s].n && (int32_t)(now - p->snd[s].offAt) >= 0) { note(p->snd[s].n, 0); p->snd[s].n = 0; }
  while (p->nq && (int32_t)(now - p->q[0].at) >= 0) {   /* queued notes that are due, in order */
    const unsigned n = p->q[0].n, l = p->q[0].l; const uint32_t at = p->q[0].at;
    for (unsigned k = 1; k < p->nq; k++) p->q[k - 1] = p->q[k];
    p->nq--; ms1_pat_fire(p, note, n, l, at, stepMs);
  }
  if ((int32_t)(now - p->nextOn) < 0) return;
  if (p->fin) { p->play = -1; if (!ms1_pat_sounding(p) && !p->nq) { p->run = 0; p->fin = 0; } return; }   /* the end of the song: the last step is over, the notes ring out */
  if (p->next >= p->steps) p->next = 0;
  p->play = (int8_t)p->next;
  p->next = (uint8_t)((p->next + 1U) % p->steps);
  p->frac = (uint16_t)(p->frac + (stepQ & 255u)); p->nextOn += stepMs; if (p->frac >= 256u) { p->frac = (uint16_t)(p->frac - 256u); p->nextOn++; }
  if ((int32_t)(now - p->nextOn) > (int32_t)stepMs) p->nextOn = now;   /* fell far behind (a long flash write): resynchronise */
  if (p->next == 0 && wrap) wrap(p);
  if (!p->fin) ms1_pat_queue(p, p->next, p->nextOn, stepMs);   /* the following step is queued now so that a nudge can start it before its grid time */
}
static inline void ms1_pat_tick(struct ms1_pat *p, uint32_t now, ms1_pat_note_fn note) { ms1_pat_tick_w(p, now, note, 0); }
#endif

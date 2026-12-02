/* MS-1 pattern player: a 16-step note pattern for auditioning a patch without holding keys.  Runs in the control task (called from ms1_app_poll),
 * sixteenth-note steps at its own tempo, plays through the same key path as the panel keys.  Lives in RAM only (not stored with programs).
 * Header-only so it can be tested on the host. */
#ifndef MS1_PAT_H
#define MS1_PAT_H
#include <stdint.h>
struct ms1_pat {
  uint8_t note[16], len[16];        /* MIDI note per step, 0 = rest; length in steps of the note starting there (use ms1_pat_len(), which limits it) */
  uint8_t steps, gate; uint16_t tempo;   /* pattern length 1..16, gate 5..100 % of a step, BPM 40..240 */
  uint8_t run, next, sounding, curNote, covered; int8_t play;   /* running; next step to start; a note is sounding; its number; step started last (-1 none) */
  uint32_t nextOn, offAt; uint16_t frac;   /* ms times; frac = 1/256 ms carry so odd tempos do not drift */
};
static inline void ms1_pat_init(struct ms1_pat *p) {
  static const uint8_t demo[16] = {48, 60, 55, 60, 51, 63, 0, 48, 60, 55, 67, 0, 53, 56, 60, 0};   /* C3 C4 G3 C4 Eb3 Eb4 - C3 C4 G3 G4 - F3 Ab3 C4 - */
  uint8_t *b = (uint8_t *)p; for (unsigned i = 0; i < sizeof *p; i++) b[i] = 0;
  for (unsigned i = 0; i < 16; i++) { p->note[i] = demo[i]; p->len[i] = 1; }
  p->steps = 16; p->gate = 60; p->tempo = 120; p->play = -1;
}
/* A note lasts until the next note, the end of the pattern or its own length, whichever comes first. */
static inline unsigned ms1_pat_maxlen(const struct ms1_pat *p, unsigned i) { unsigned m = 1; while (i + m < p->steps && !p->note[i + m]) m++; return m; }
static inline unsigned ms1_pat_len(const struct ms1_pat *p, unsigned i) { const unsigned m = ms1_pat_maxlen(p, i), l = p->len[i & 15] ? p->len[i & 15] : 1U; return l < m ? l : m; }
/* note(n, v): v = 100 note on, 0 note off */
typedef void (*ms1_pat_note_fn)(unsigned n, unsigned v);
static inline void ms1_pat_release(struct ms1_pat *p, ms1_pat_note_fn note) { if (p->sounding) { note(p->curNote, 0); p->sounding = 0; } }
static inline void ms1_pat_stop(struct ms1_pat *p, ms1_pat_note_fn note) { ms1_pat_release(p, note); p->run = 0; p->play = -1; p->covered = 0; }
static inline void ms1_pat_start(struct ms1_pat *p, uint32_t now) { p->run = 1; p->next = 0; p->nextOn = now; p->frac = 0; p->play = -1; p->covered = 0; }
static inline void ms1_pat_tick(struct ms1_pat *p, uint32_t now, ms1_pat_note_fn note) {
  if (!p->run) return;
  if (p->sounding && (int32_t)(now - p->offAt) >= 0) ms1_pat_release(p, note);
  if ((int32_t)(now - p->nextOn) < 0) return;
  const uint32_t stepQ = 3840000u / (p->tempo < 40 ? 40u : p->tempo > 240 ? 240u : p->tempo);   /* a sixteenth in 1/256 ms */
  const uint32_t stepMs = stepQ >> 8;
  if (!p->covered) ms1_pat_release(p, note);   /* a step under a long note leaves it sounding */
  if (p->next >= p->steps) p->next = 0;
  const uint8_t i = p->next, n = p->note[i];
  p->play = (int8_t)i;
  if (p->covered) p->covered--;
  else if (n) {
    const unsigned l = ms1_pat_len(p, i);
    note(n, 100); p->curNote = n; p->sounding = 1; p->covered = (uint8_t)(l - 1U);
    p->offAt = p->nextOn + (l - 1U) * stepMs + stepMs * (p->gate > 100 ? 100u : p->gate) / 100u;   /* the gate shortens the last step only */
  }
  p->next = (uint8_t)((i + 1U) % p->steps);
  p->frac = (uint16_t)(p->frac + (stepQ & 255u)); p->nextOn += stepMs; if (p->frac >= 256u) { p->frac = (uint16_t)(p->frac - 256u); p->nextOn++; }
  if ((int32_t)(now - p->nextOn) > (int32_t)stepMs) p->nextOn = now;   /* fell far behind (a long flash write): resynchronise */
}
#endif

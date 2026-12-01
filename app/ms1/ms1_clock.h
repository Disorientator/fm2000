/* MS-1 MIDI clock input: tempo from the pulse timestamps (24 per quarter note), run state, presence.  Header-only so it can be tested on the host. */
#ifndef MS1_CLOCK_H
#define MS1_CLOCK_H
#include <stdint.h>
struct ms1_clock {
  uint32_t win[25]; uint8_t idx, count; uint32_t lastTs; float bpm;   /* timestamps (24-bit ms) of the last 25 pulses; measured tempo, 0 = unknown */
  uint32_t seenAt; uint8_t seen, run;                                /* when a pulse was last processed; transport state */
};
static inline void ms1_clock_init(struct ms1_clock *c) { uint8_t *b = (uint8_t *)c; for (unsigned i = 0; i < sizeof *c; i++) b[i] = 0; c->run = 1; }
/* One 0xF8 pulse that arrived at ts (ms, 24 bits). nowMs is the processing time (presence). */
static inline void ms1_clock_pulse(struct ms1_clock *c, uint32_t ts, uint32_t nowMs) {
  ts &= 0xFFFFFFu;
  if (c->count && ((ts - c->lastTs) & 0xFFFFFFu) > 250u) c->count = 0;   /* a gap longer than a 10 BPM beat: the clock stopped, measure again */
  c->lastTs = ts; c->win[c->idx] = ts; c->idx = (uint8_t)((c->idx + 1) % 25); if (c->count < 25) c->count++;
  if (c->count == 25) {   /* 24 intervals = one quarter note */
    const uint32_t dt = (ts - c->win[c->idx]) & 0xFFFFFFu;   /* idx now points at the oldest entry */
    if (dt > 0) { float b = 60000.f / (float)dt; if (b >= 20.f && b <= 300.f) c->bpm = b; }
  }
  c->seenAt = nowMs; c->seen = 1;
}
static inline int ms1_clock_present(const struct ms1_clock *c, uint32_t nowMs) { return c->seen && (uint32_t)(nowMs - c->seenAt) < 500u; }
#endif

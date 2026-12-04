#include "ms1_arp.h"
#include "ms1_size.h"

static const float kRes[6] = { 1.f / 24, 1.f / 16, 1.f / 12, 1.f / 8, 1.f / 6, 1.f / 4 };   /* fraction of a whole note */
struct ap { uint8_t on, latch, target, type, range, gate, res; int8_t swing; uint16_t tempo; };
MS1_SZ static void params(const struct ms1_synth *s, struct ap *p) {
  const uint8_t *r = ms1_raw_program(s);
  p->on = r[32] >> 7; p->latch = (r[32] >> 6) & 1; p->target = (r[32] >> 4) & 3; if (p->target > 2) p->target = 0;
  p->type = r[33] & 15; if (p->type > 5) p->type = 0; p->range = (r[33] >> 4) & 3;
  p->gate = r[34] > 100 ? 100 : r[34]; p->res = r[35] > 5 ? 1 : r[35]; p->swing = (int8_t)r[36];
  p->tempo = (uint16_t)((r[30] << 8) | r[31]); if (p->tempo < 20 || p->tempo > 300) p->tempo = 120;
}
MS1_SZ int ms1_arp_enabled(const struct ms1_synth *s) { return ms1_raw_program(s)[32] >> 7; }
MS1_SZ void ms1_arp_init(struct ms1_arp *a) { uint8_t *b = (uint8_t *)a; for (unsigned i = 0; i < sizeof *a; i++) b[i] = 0; a->rng = 0x9E3779B9u; }

MS1_SZ static void play(struct ms1_synth *s, const struct ms1_arp *a, uint8_t n, uint8_t v, int on) {
  if (a->curPart > 1) { if (on) ms1_note_on_auto(s, n, v, 2); else ms1_note_off(s, n); }
  else { if (on) ms1_note_on_auto(s, n, v, (int)a->curPart); else ms1_note_off_part(s, n, a->curPart); }
}
MS1_SZ static void stop_step(struct ms1_synth *s, struct ms1_arp *a) {
  for (unsigned i = 0; i < a->curN; i++) play(s, a, a->cur[i], 0, 0);
  a->curN = 0; a->sounding = 0;
}
MS1_SZ void ms1_arp_reset(struct ms1_synth *s, struct ms1_arp *a) {
  stop_step(s, a); a->nHeld = 0; a->phys = 0; a->running = 0; a->step = 0;
}
MS1_SZ static void remove_held(struct ms1_arp *a, uint8_t note) {
  unsigned k = 0; for (unsigned i = 0; i < a->nHeld; i++) if (a->held[i] != note) { a->held[k] = a->held[i]; a->vel[k] = a->vel[i]; k++; }
  a->nHeld = (uint8_t)k;
}
MS1_SZ int ms1_arp_key(struct ms1_synth *s, struct ms1_arp *a, uint8_t note, uint8_t vel, int on) {
  struct ap p; params(s, &p);
  if (!p.on) {
    if (a->wasOn) { ms1_arp_reset(s, a); a->wasOn = 0; }
    return 0;
  }
  a->wasOn = 1;
  /* timbre that is not the arpeggiator target keeps playing from the keyboard */
  if (p.target != 0) { unsigned other = p.target == 1 ? 1 : 0; if (on) ms1_note_on_part(s, note, vel, other); else ms1_note_off_part(s, note, other); }
  if (on) {
    if (p.latch && a->phys == 0) { stop_step(s, a); a->nHeld = 0; a->running = 0; }   /* a new chord replaces the latched one */
    remove_held(a, note);
    if (a->nHeld < MS1_ARP_MAX) { a->held[a->nHeld] = note; a->vel[a->nHeld] = vel; a->nHeld++; }
    if (a->phys == 0) ms1_sync_timbre(s, p.target == 0 ? 2 : (p.target == 1 ? 0 : 1));   /* first physical key restarts the timbre sync; arpeggiator-generated notes do not */
    if (a->phys < 255) a->phys++;
  } else {
    if (a->phys) a->phys--;
    if (!p.latch) remove_held(a, note);
  }
  return 1;
}
MS1_SZ static uint32_t rnd(struct ms1_arp *a) { uint32_t r = a->rng; r ^= r << 13; r ^= r >> 17; r ^= r << 5; a->rng = r; return r; }
MS1_SZ void ms1_arp_tick(struct ms1_synth *s, struct ms1_arp *a, uint32_t nowMs) {
  struct ap p; params(s, &p);
  if (!p.on) { if (a->wasOn) { ms1_arp_reset(s, a); a->wasOn = 0; } return; }
  a->wasOn = 1;
  const double now = (double)nowMs;
  if (a->sounding && now >= a->offAt) stop_step(s, a);
  if (!a->nHeld) { if (a->sounding) stop_step(s, a); a->running = 0; return; }
  if (!a->running) { if (a->ext) return; a->running = 1; a->step = 0; a->nextOn = now; }   /* external clock: the first pulse of a step starts it */
  if (now < a->nextOn) return;
  const double bpm = a->ext && a->extBpm > 0.f ? (double)a->extBpm : (double)p.tempo;
  const double stepMs = (double)kRes[p.res] * 240000.0 / bpm;
  /* sort the held keys */
  uint8_t sn[MS1_ARP_MAX], sv[MS1_ARP_MAX]; unsigned n = a->nHeld;
  for (unsigned i = 0; i < n; i++) { sn[i] = a->held[i]; sv[i] = a->vel[i]; }
  for (unsigned i = 1; i < n; i++) { uint8_t kn = sn[i], kv = sv[i]; int j = (int)i - 1; while (j >= 0 && sn[j] > kn) { sn[j + 1] = sn[j]; sv[j + 1] = sv[j]; j--; } sn[j + 1] = kn; sv[j + 1] = kv; }
  stop_step(s, a);
  a->curPart = p.target == 0 ? 2 : (uint8_t)(p.target == 1 ? 0 : 1);
  if (p.type == 5) {                                                   /* trigger: the whole chord on every step */
    for (unsigned i = 0; i < n; i++) { a->cur[i] = sn[i]; play(s, a, sn[i], sv[i], 1); }
    a->curN = (uint8_t)n;
  } else {
    uint8_t pn[MS1_ARP_MAX * 4], pv[MS1_ARP_MAX * 4]; unsigned m = 0;
    for (unsigned o = 0; o <= p.range; o++) for (unsigned i = 0; i < n; i++) { unsigned k = sn[i] + 12 * o; if (k <= 127) { pn[m] = (uint8_t)k; pv[m] = sv[i]; m++; } }
    unsigned idx;
    switch (p.type) {
      case 1: idx = m - 1 - a->step % m; break;
      case 2: { unsigned per = m > 1 ? 2 * m - 2 : 1, k = a->step % per; idx = k < m ? k : 2 * m - 2 - k; } break;
      case 3: { unsigned per = 2 * m, k = a->step % per; idx = k < m ? k : 2 * m - 1 - k; } break;
      case 4: idx = rnd(a) % m; break;
      default: idx = a->step % m; break;
    }
    a->cur[0] = pn[idx]; a->curN = 1; play(s, a, pn[idx], pv[idx], 1);
  }
  a->sounding = 1;
  a->offAt = a->nextOn + stepMs * (double)p.gate / 100.0;
  { double gl = stepMs * (double)p.gate / 100.0, pre = gl * 0.4 < 35.0 ? gl * 0.4 : 35.0; a->offAt -= pre; }   /* measured: the real unit's audible gate = gate% of a step including the amp release tail */
  if (p.gate >= 100) a->offAt = a->nextOn + stepMs;          /* legato: the next step replaces this one */
  /* swing (measured): odd steps are delayed by swing% of a step */
  double swing = (double)p.swing / 100.0 * stepMs;
  a->step++;
  if (a->ext) { a->nextOn = 1e18; return; }   /* the next pulse boundary schedules the next step */
  a->nextOn += stepMs + ((a->step & 1) ? swing : -swing);
  if (a->nextOn < now - stepMs) a->nextOn = now;           /* fell far behind (e.g. a long flash write): resynchronise */
}

/* ---- external MIDI clock ---------------------------------------------------------------- */
MS1_SZ void ms1_arp_ext(struct ms1_synth *s, struct ms1_arp *a, int on, float bpm) {
  if (a->ext && !on) { stop_step(s, a); a->running = 0; }   /* back to the internal clock: restart from the next tick */
  a->ext = (uint8_t)(on ? 1 : 0); a->extBpm = bpm;
}
MS1_SZ void ms1_arp_clock_start(struct ms1_synth *s, struct ms1_arp *a) { (void)s; a->pulse = 0; a->step = 0; a->running = 0; a->extRun = 1; a->nextOn = 1e18; }
MS1_SZ void ms1_arp_clock_run(struct ms1_synth *s, struct ms1_arp *a, int run) {
  a->extRun = (uint8_t)(run ? 1 : 0);
  if (!run && a->ext) { stop_step(s, a); a->running = 0; }
}
MS1_SZ void ms1_arp_clock(struct ms1_synth *s, struct ms1_arp *a, uint32_t nowMs) {
  if (!a->ext || !a->extRun) return;
  struct ap p; params(s, &p);
  if (!p.on || !a->nHeld) { a->pulse++; return; }
  static const uint8_t kPulses[6] = { 4, 6, 8, 12, 16, 24 };   /* pulses per step for 1/24 .. 1/4 (24 pulses per quarter note) */
  if (a->pulse % kPulses[p.res] == 0) {
    if (!a->running) { a->running = 1; a->step = 0; }
    const double stepMs = (double)kRes[p.res] * 240000.0 / (double)(a->extBpm > 0.f ? a->extBpm : (float)p.tempo);
    a->nextOn = (double)nowMs + ((a->step & 1) ? (double)p.swing / 100.0 * stepMs : 0.0);
  }
  a->pulse++;
}

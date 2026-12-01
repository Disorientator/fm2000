/* MS-1 arpeggiator (control task).  Reads the arpeggio settings from the program bytes (Korg MS2000 MIDI
 * Implementation TABLE 1, bytes 30..36) and plays the held notes into the synth. */
#ifndef MS1_ARP_H
#define MS1_ARP_H
#include <stdint.h>
#include "ms1_synth.h"

#define MS1_ARP_MAX 16                 /* held keys */
struct ms1_arp {
  uint8_t held[MS1_ARP_MAX], vel[MS1_ARP_MAX], nHeld, phys;   /* held (possibly latched) keys; physically pressed count */
  uint8_t cur[MS1_ARP_MAX], curN, curPart, sounding;          /* notes of the step currently sounding */
  uint32_t step, rng; double nextOn, offAt; uint8_t running, wasOn;
  uint8_t ext, extRun; float extBpm; uint32_t pulse;   /* external MIDI clock: steps start on clock pulses */
};
void ms1_arp_init(struct ms1_arp *a);
/* Release everything the arpeggiator is holding (program change, arp switched off). */
void ms1_arp_reset(struct ms1_synth *s, struct ms1_arp *a);
/* Route a key: returns 1 when the arpeggiator took the key (the caller must not play it), 0 when it is off. */
int ms1_arp_key(struct ms1_synth *s, struct ms1_arp *a, uint8_t note, uint8_t vel, int on);
/* Call every few milliseconds from the control task. */
void ms1_arp_tick(struct ms1_synth *s, struct ms1_arp *a, uint32_t nowMs);
int ms1_arp_enabled(const struct ms1_synth *s);
/* External clock.  ms1_arp_ext() switches it on or off (with the measured tempo); ms1_arp_clock() is called for every clock pulse (24 per quarter note),
 * ms1_arp_clock_start() for MIDI Start (restarts the pattern), ms1_arp_clock_run() for Start / Continue (1) and Stop (0). */
void ms1_arp_ext(struct ms1_synth *s, struct ms1_arp *a, int on, float bpm);
void ms1_arp_clock(struct ms1_synth *s, struct ms1_arp *a, uint32_t nowMs);
void ms1_arp_clock_start(struct ms1_synth *s, struct ms1_arp *a);
void ms1_arp_clock_run(struct ms1_synth *s, struct ms1_arp *a, int run);
#endif

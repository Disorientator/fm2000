/* MS-1 program storage in the FM-1 user Flash partition (control task only). */
#ifndef MS1_STORE_H
#define MS1_STORE_H
#include <stdint.h>
#define MS1_SLOTS 128
#define MS1_SLOT_BYTES 254
/* Sector 0..7 of the user partition hold 128 records of 256 bytes: 254 program bytes + CRC-16. */
/* 0 ok, -1 empty or corrupt, -2 flash unavailable. */
int ms1_store_read(unsigned slot, uint8_t out[MS1_SLOT_BYTES]);
/* Queues the record in a RAM sector image; ms1_store_poll writes it after the flash has been idle. 0 ok, <0 error. */
int ms1_store_write(unsigned slot, const uint8_t in[MS1_SLOT_BYTES]);
int ms1_store_clear(unsigned slot);   /* makes the slot empty (it loads INIT again) */
/* Call regularly. Writes a changed sector 400 ms after the last change (or at once when force != 0). Returns 1 while a write is pending. */
int ms1_store_poll(uint32_t now_ms, int force);
uint16_t ms1_crc16(const uint8_t *data, unsigned bytes);

/* Global settings (MIDI channel, master tune, transpose), kept in the sector after the 128 program slots. */
struct ms1_globals { uint8_t midiCh; int8_t tune, transpose, clock; uint8_t patAuto; };   /* patAuto: 1 = the pattern is saved automatically (default), 0 = only with SAVE on the pattern page */   /* clock: 0 internal, 1 external (MIDI clock), 2 auto */   /* midiCh 0 = omni, 1..16; tune -50..+50 cents; transpose -12..+12 semitones */
int ms1_globals_load(struct ms1_globals *g);          /* 0 = stored values, -1 = defaults (omni, 0, 0, internal clock, pattern auto-save on) */
void ms1_globals_save(const struct ms1_globals *g);   /* queued; written 800 ms after the last change when the flash has room for the extra sector */

/* The working pattern (136 bytes, see ms1_pat.h), kept in the second record of the same sector as the global settings.  Written 800 ms after the last
 * change, and not while hold != 0 (the caller holds it while the pattern is running).  Programs are never touched. */
#define MS1_PAT_BYTES 136
int ms1_pattern_load(uint8_t out[MS1_PAT_BYTES]);          /* 0 = stored pattern, -1 = none or corrupt */
void ms1_pattern_save(const uint8_t in[MS1_PAT_BYTES]);    /* queued */
void ms1_pattern_hold(int hold);                           /* a forced ms1_store_poll still writes a held pattern */
#endif

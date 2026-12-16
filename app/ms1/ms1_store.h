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
struct ms1_globals { uint8_t midiCh; int8_t tune, transpose, clock; uint8_t patAuto, songLoop, theme; };   /* theme: accent colour 0..5 (see ms1_scene.h) */   /* songLoop: 1 = the song starts again after its last entry, 0 = it stops */
   /* patAuto: 1 = the pattern is saved automatically (default), 0 = only with SAVE on the pattern page */   /* clock: 0 internal, 1 external (MIDI clock), 2 auto */   /* midiCh 0 = omni, 1..16; tune -50..+50 cents; transpose -12..+12 semitones */
int ms1_globals_load(struct ms1_globals *g);          /* 0 = stored values, -1 = defaults (omni, 0, 0, internal clock, pattern auto-save on) */
void ms1_globals_save(const struct ms1_globals *g);   /* queued; written 800 ms after the last change when the flash has room for the extra sector */

/* 32 pattern slots (200 bytes each, see ms1_pat.h) and the song, kept in the records after the global settings (three sectors after the programs: settings, slots 1-8, the song and slots 9-14 in the first one, slots 15-30 in the second, 31-32 in the third).  Written 800 ms after the
 * last change, and not while hold != 0 (the caller holds them while a pattern or the song is running).  Programs are never touched.  Slot 0 is the single
 * working pattern of the earlier versions. */
#define MS1_PAT_BYTES 200
#define MS1_PAT_SLOTS 32
#define MS1_SONG_MAX 16        /* song entries (two pages of eight tiles); the stored record still has room for 64, see ms1_song_load */
struct ms1_song { uint8_t len, on; uint8_t slot[MS1_SONG_MAX], reps[MS1_SONG_MAX]; uint8_t cur; };   /* len entries of (pattern slot, repeats 1..16); on = PLAY/STOP plays the song; cur = the slot being edited (not part of the comparison for "modified") */
int ms1_pattern_load(unsigned slot, uint8_t out[MS1_PAT_BYTES]);          /* 0 = stored pattern (or the queued one), -1 = none or corrupt */
void ms1_pattern_save(unsigned slot, const uint8_t in[MS1_PAT_BYTES]);    /* queued */
void ms1_pattern_hold(int hold);                           /* a forced ms1_store_poll still writes held patterns */
int ms1_song_load(struct ms1_song *s);                     /* 0 = stored song, -1 = none or invalid */
void ms1_song_save(const struct ms1_song *s);              /* queued */

/* DWGS user waves: 64 records of 256 bytes in four sectors after the pattern sectors.  Written by the wave page from the owner's own unit (SysEx 0x20);
 * without them the placeholder waves are used.  Payload (MS1_WAVE_PAYLOAD bytes): [0] level in 0.25 dB against a saw (int8), [1] harmonics (1..MS1_WAVE_MAXH),
 * then MS1_WAVE_MAXH amplitude codes (0 = none, c = (c-255)*0.4 dB re the strongest), then MS1_WAVE_MAXH phase bytes (2*pi/256). */
#ifndef MS1_WAVES
#define MS1_WAVES 64
#define MS1_WAVE_MAXH 100
#define MS1_WAVE_PAYLOAD (3 + 2 * MS1_WAVE_MAXH)   /* 203 = 29 groups of 7 for the 7-bit packing; the last byte is spare */
#endif
int ms1_wave_capacity(void);                                        /* waves the flash has room for, 0..64 (0 = this unit's flash is too small) */
int ms1_wave_read(unsigned n, uint8_t out[MS1_WAVE_PAYLOAD]);       /* 0 = stored wave, -1 = none or corrupt */
int ms1_wave_write(unsigned n, const uint8_t in[MS1_WAVE_PAYLOAD]); /* queued like the programs; 0 ok, <0 error */
int ms1_wave_clear(unsigned n);
unsigned ms1_wave_count(void);                                      /* stored waves */
#endif

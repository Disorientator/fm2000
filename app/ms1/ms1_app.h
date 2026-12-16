/* MS-1 application layer: ties the synth core to the FM-1 SDK (MIDI, SysEx, storage, audio hook). */
#ifndef MS1_APP_H
#define MS1_APP_H
#include <stdint.h>
#include "fm1.h"
#include "ms1_store.h"

/* Audio ISR: fills FM1_BLOCK_FRAMES stereo Q23 frames. */
FM1_AUDIO_CODE void ms1_app_render(int32_t *out);

/* Control task. */
void ms1_app_init(void);                 /* before audio produces sound; safe to call once */
void ms1_app_poll(uint32_t now_ms);      /* every control tick */
void ms1_app_tap_enable(int on);   /* HOME screen: switch the audio tap (the scope samples) on or off */
unsigned ms1_app_tap_get(const int16_t **buf);   /* the ring of 512 mono samples (about 11 kHz): *buf is the ring, the return value the write position (the oldest sample is at that index) */
void ms1_ui_get_state(uint8_t o[4]);     /* page, timbre, octave, last edit page */
#ifdef FM1_HOST_TEST
void ms1_ui_set_state(unsigned page, unsigned tb, unsigned oct, unsigned last);
#endif
int  ms1_app_slot(void);                 /* 0..127, or -1 for the edit buffer (SysEx) */
void ms1_app_select(unsigned slot);      /* load a stored program */
int  ms1_app_store_to(unsigned slot);    /* save the current program into another slot and switch to it; 0 ok */
int  ms1_app_delete(unsigned slot);      /* empty a slot */
void ms1_app_init_edit(void);            /* replace the edit buffer with the INIT program (not stored) */
int  ms1_app_save(void);                 /* store the current program in its slot; 0 ok */
const struct ms1_globals *ms1_app_globals(void);               /* MIDI channel, master tune, transpose */
void ms1_app_set_globals(const struct ms1_globals *g);          /* applies and saves them */
float ms1_app_clock_bpm(void);                                 /* tempo measured from incoming MIDI clock, 0 = none */
int  ms1_app_clock_active(void);                               /* 1 while the external clock drives the tempo */
int  ms1_app_seq_step(unsigned part);    /* playing step of timbre part's motion sequence, -1 when off */
const uint8_t *ms1_app_program(void);    /* 254 current program bytes */
void ms1_app_edit(unsigned offset, uint8_t value);
unsigned ms1_app_modified(void);
void ms1_app_note(unsigned note, unsigned velocity);   /* velocity 0 = release; panel keys */
void ms1_app_all_off(void);
unsigned ms1_app_arp_held(void);           /* keys the arpeggiator holds now */
struct ms1_pat;   /* pattern player (ms1_pat.h): the panel edits it directly, both run in the control task */
struct ms1_pat *ms1_app_pat(void);
int ms1_app_pat_modified(void);            /* the pattern differs from the stored one */
void ms1_app_pat_save(uint32_t now_ms);    /* store it now */
void ms1_app_pat_clear(uint32_t now_ms);   /* the pattern being edited empty (no notes, 16 steps, 120 BPM), stored now */
const struct ms1_pat *ms1_app_player(void);   /* the song player (its sounding notes light the keys) */
struct ms1_song; struct ms1_song *ms1_app_song(void);   /* the song: the panel edits it directly */
unsigned ms1_app_pat_slot(void);            /* the pattern slot being edited, 0..7 */
void ms1_app_pat_select(unsigned slot);     /* edit another slot (what was edited stays stored) */
int ms1_app_song_modified(void);
void ms1_app_song_save(uint32_t now_ms);
int ms1_app_running(void);                  /* a pattern or the song plays */
int ms1_app_song_rep(void);                 /* the pass of the playing entry's repeats (0 = first) */
int ms1_app_song_pos(void);                 /* entry of the song playing now, -1 when the song does not play */
int ms1_app_play_step(void);                /* step of the pattern being edited that plays now, -1 when it does not */
void ms1_app_pat_stop(void);
void ms1_app_pat_toggle(uint32_t now_ms);   /* start / stop; stopping releases its note */
/* One-line status message with a 2.5 s lifetime; NULL when none. */
const char *ms1_app_notice(uint32_t now_ms);
void ms1_app_notify(const char *text);

/* Controller stream (SysEx command 7): while set, ms1_ui.c reports every panel event as  F0 7D 'M' 'S' '1' 60 <btn lo> <btn hi> <keys x4> <enc x7> F7. */
extern uint8_t ms1_ctl_stream;
extern uint8_t ms1_ctl_exact;   /* bit i set: parameter knob i (encoder 2 + i) gets its steps unaccelerated, because they were accelerated on the real unit already */
/* Provided by the sealed engine library: physical MASTER knob -> output level. */
int groove_master_update(unsigned adc);
/* MIDI/SysEx entry points.  The SDK hooks themselves (fm1_app_midi_received / fm1_app_sysex) are defined in
 * app/midi_router.c: the build compiles that file without LTO, which is required for the definitions to
 * override the sealed library's weak defaults. */
#include <stddef.h>
void ms1_app_midi_in(unsigned source, const uint8_t *m, size_t n);
void ms1_app_sysex_in(const uint8_t *m, size_t n);

#endif

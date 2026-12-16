/* MS-1 application layer.  Written for this project against the public FM-1 SDK headers. */
#include "ms1_size.h"
#include "ms1_app.h"
#include "ms1_clock.h"
#include "ms1_synth.h"
#include "ms1_store.h"
#include "ms1_arp.h"
#include "ms1_pat.h"
#include "fm1.h"
#include "fm1_engine_control.h"
#include <string.h>
#include <stdlib.h>

#define RATE 44118.f   /* real I2S rate of the FM-1 (FM1_AUDIO_HARDWARE_RATE) */

static struct ms1_synth synth;
static struct ms1_arp arp;
static void key(unsigned n, unsigned v) {
    if ((ms1_features(&synth) & MS1_FEAT_ARP) && ms1_arp_key(&synth, &arp, (uint8_t)n, (uint8_t)v, v != 0)) return;
    if (v) ms1_note_on(&synth, (uint8_t)n, (uint8_t)v); else ms1_note_off(&synth, (uint8_t)n);
}
static struct ms1_pat pat, sng; static uint8_t pat_slot, pat_saved[MS1_PAT_BYTES], pat_mod; static uint32_t pat_chk;   /* pat: the pattern being edited (slot pat_slot); it plays itself in pattern mode.  sng: the song player, which plays copies of the slots.  pat_saved: what is stored (or queued to be) for pat_slot; pat_mod: pat differs from it */
static struct ms1_song song, song_saved; static uint8_t song_mod, sp_pos, sp_rep;   /* the song, as stored; position (entry, pass of its repeats) */
static uint32_t kheld[4];   /* keys held from the panel or MIDI (not the pattern player), one bit per note: the ARP 1/2 graph shows them even when the arpeggiator is off */
static void key_in(unsigned n, unsigned v) { if (n < 128) { if (v) kheld[n >> 5] |= 1u << (n & 31); else kheld[n >> 5] &= ~(1u << (n & 31)); } key(n, v); }
static void kheld_clear(void) { kheld[0] = kheld[1] = kheld[2] = kheld[3] = 0; }
static void pat_note(unsigned n, unsigned v) { key(n, v); }   /* the patterns play through the key path (arpeggiator, split / layer) like the panel keys */
struct ms1_pat *ms1_app_pat(void) { return &pat; }
const struct ms1_pat *ms1_app_player(void) { return &sng; }
struct ms1_song *ms1_app_song(void) { return &song; }
unsigned ms1_app_pat_slot(void) { return pat_slot; }
int ms1_app_pat_modified(void) { return pat_mod; }
int ms1_app_song_modified(void) { return song_mod; }
int ms1_app_song_rep(void) { return sp_rep; }   /* the pass of the playing entry's repeats, 0 = first */
int ms1_app_running(void) { return pat.run || sng.run; }
int ms1_app_song_pos(void) { return sng.run && !sng.fin ? (int)sp_pos : -1; }
static unsigned sp_slot_now(void);
int ms1_app_play_step(void) { return pat.run ? pat.play : sng.run && sp_slot_now() == pat_slot ? sng.play : -1; }
MS1_SZ static void pat_load_slot(unsigned slot) {   /* the stored pattern of the slot into pat (an empty one when there is none); the player state stays */
    uint8_t r[MS1_PAT_BYTES];
    if (ms1_pattern_load(slot, r) != 0 || ms1_pat_unpack(&pat, r) != 0) { ms1_pat_blank(&pat); ms1_pat_pack(&pat, r); }
    memcpy(pat_saved, r, sizeof r); pat_mod = 0; pat_slot = (uint8_t)slot;
}
MS1_SZ void ms1_app_pat_select(unsigned slot) {   /* the slot to edit: what was edited in the one left is kept (queued like an automatic save) */
    slot %= MS1_PAT_SLOTS; if (slot == pat_slot) return;
    uint8_t r[MS1_PAT_BYTES]; ms1_pat_pack(&pat, r); if (memcmp(r, pat_saved, sizeof r)) ms1_pattern_save(pat_slot, r);
    pat_load_slot(slot); song.cur = (uint8_t)slot;
}
#ifdef FM1_HOST_TEST
void ms1_app_pat_reset_all(void) {   /* browser prototype only (never in the firmware): every pattern slot empty, slot 1 being edited, so a recorded script replays from the same start */
    struct ms1_pat b; ms1_pat_init(&b); uint8_t r[MS1_PAT_BYTES]; ms1_pat_pack(&b, r); ms1_app_pat_stop();
    for (unsigned s = 0; s < MS1_PAT_SLOTS; s++) ms1_pattern_save(s, r);
    pat_load_slot(0); song.cur = 0;
}
void ms1_app_pat_dump(uint8_t *o) {   /* all slots, MS1_PAT_BYTES each (the one being edited from memory) */
    for (unsigned s = 0; s < MS1_PAT_SLOTS; s++) { if (s == pat_slot) ms1_pat_pack(&pat, o + s * MS1_PAT_BYTES); else if (ms1_pattern_load(s, o + s * MS1_PAT_BYTES) != 0) memset(o + s * MS1_PAT_BYTES, 0, MS1_PAT_BYTES); }
}
#endif
static uint8_t sp_slot;   /* the slot the song player plays now */
static struct ms1_globals glob;   /* (defined again below with the other settings) */
static unsigned sp_slot_now(void) { return sp_slot; }
MS1_SZ static void song_data(unsigned slot) {   /* the pattern of the slot into the song player (the slot being edited plays as it is now) */
    sp_slot = (uint8_t)slot;
    if (slot == pat_slot) { ms1_pat_copy_data(&sng, &pat); return; }
    uint8_t r[MS1_PAT_BYTES]; if (ms1_pattern_load(slot, r) != 0 || ms1_pat_unpack(&sng, r) != 0) ms1_pat_blank(&sng);
}
MS1_SZ static void song_wrap(struct ms1_pat *p) {   /* a pass of the song player ended: repeat, go on to the next entry, loop or end */
    if (++sp_rep >= song.reps[sp_pos]) {
        sp_rep = 0;
        if (++sp_pos >= song.len) { if (glob.songLoop) sp_pos = 0; else { p->fin = 1; return; } }
    }
    song_data(song.slot[sp_pos]);
}
MS1_SZ void ms1_app_pat_save(uint32_t now) {   /* SAVE on the pattern page: written now, even while it plays */
    uint8_t r[MS1_PAT_BYTES]; ms1_pat_pack(&pat, r); memcpy(pat_saved, r, sizeof r); pat_mod = 0; ms1_pattern_save(pat_slot, r);
    (void)ms1_store_poll(now, 1); (void)ms1_store_poll(now, 1);   /* the second call writes the sector when the first one had a program write to finish */
}
MS1_SZ void ms1_app_pat_clear(uint32_t now) { ms1_pat_blank(&pat); ms1_app_pat_save(now); }   /* the player state is not touched: notes already sounding end as scheduled */
MS1_SZ void ms1_app_song_save(uint32_t now) { song_saved = song; song_mod = 0; ms1_song_save(&song); (void)ms1_store_poll(now, 1); (void)ms1_store_poll(now, 1); }
MS1_SZ void ms1_app_pat_toggle(uint32_t now) {   /* start / stop: the song when song mode is on, else the pattern being edited */
    if (pat.run || sng.run) { ms1_pat_stop(&pat, pat_note); ms1_pat_stop(&sng, pat_note); }
    else if (song.on) { sp_pos = 0; sp_rep = 0; song_data(song.slot[0]); ms1_pat_start(&sng, now); }
    else ms1_pat_start(&pat, now);
}
static volatile uint8_t ready;
#define WARM_HOLD 140U   /* blocks of silence after start-up (about 0.4 s) */
#define WARM_RAMP 35U    /* blocks of fade-in (about 0.1 s) */
static uint16_t warm;
static int slot_now = -1;
static uint8_t modified;
static uint8_t want[MS1_PROG_BYTES];
static uint8_t want_valid;
static const char *notice_text;
static uint32_t notice_until;

/* ---- audio ------------------------------------------------------------------------- */
/* Audio tap for the HOME scope: while the screen asks for it (tap_on), every block adds 32 samples to a ring of 512 (the mono mix, each the average of 4 frames: about 11 kHz).  Nothing runs when HOME is not shown. */
#define TAP_N 512U
static int16_t tap_buf[TAP_N]; static volatile uint32_t tap_pos; static volatile uint8_t tap_on;
void ms1_app_tap_enable(int on) { tap_on = on ? 1U : 0U; }
unsigned ms1_app_tap_get(const int16_t **buf) { *buf = tap_buf; return (unsigned)tap_pos; }
FM1_AUDIO_CODE static void tap_block(const int32_t *out) {
    uint32_t p = tap_pos;
    for (unsigned f = 0; f < FM1_BLOCK_FRAMES; f += 4U) {
        int32_t s = 0;
        for (unsigned j = 0; j < 4U; ++j) s += (out[2U * (f + j)] >> 3) + (out[2U * (f + j) + 1U] >> 3);
        s >>= 8; tap_buf[p++ & (TAP_N - 1U)] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);   /* 4 frames x 2 sides, Q23 -> Q15 */
    }
    tap_pos = p;
}
FM1_AUDIO_CODE void ms1_app_render(int32_t *out) {
    if (!ready) {
        for (unsigned i = 0; i < FM1_BLOCK_WORDS; ++i) { out[i] = 0; __asm__ volatile("" ::: "memory"); }   /* barrier: no hidden memset call (flash code) in the audio interrupt */
        return;
    }
    ms1_render_q23(&synth, out, FM1_BLOCK_FRAMES);
    /* Start-up: hold the output at silence for ~0.4 s (the I2S clocks and codec settle), then fade in over ~0.1 s, so nothing the
     * firmware renders can add to the power-on pop.  The synth keeps running underneath, so events are not lost. */
    if (warm < WARM_HOLD + WARM_RAMP) {
        const float g = warm < WARM_HOLD ? 0.f : (float)(warm - WARM_HOLD + 1U) * (1.f / (float)WARM_RAMP);
        for (unsigned i = 0; i < FM1_BLOCK_WORDS; ++i) out[i] = (int32_t)((float)out[i] * g);
        ++warm;
    }
    if (tap_on) tap_block(out);
}

/* ---- built-in starter program: a plain saw patch written for this project ----------- */
MS1_SZ static void init_program(uint8_t p[MS1_PROG_BYTES]) {
    memset(p, 0, MS1_PROG_BYTES);
    memcpy(p, "INIT Saw    ", 12);
    p[18] = 60; p[31] = 120; p[34] = 80; p[35] = 1;   /* arpeggiator gate 80%, resolution 1/16 */   /* program-level bytes as in the browser simulator */
    for (unsigned t = 0; t < 2; ++t) {
        uint8_t *b = p + 38 + 108 * t;
        b[1] = 0x40; b[3] = 64; b[4] = 66; b[5] = 64; b[6] = 64;
        b[13] = 64; b[14] = 64; b[16] = 127;
        b[20] = 84; b[21] = 22; b[22] = 64 + 24; b[23] = 64; b[24] = 64 + 32;
        b[25] = 127; b[26] = 64; b[28] = 64 + 12; b[29] = 64;
        b[31] = 70; b[32] = 24; b[33] = 40; b[34] = 2; b[35] = 60; b[36] = 127; b[37] = 40;
        b[39] = 50; b[42] = 50;
        for (unsigned i = 0; i < 4; ++i) b[45 + 2 * i] = 64;
        b[52] = 3; b[53] = 0xF0;   /* sequencer: resolution 1/16, last step 16 (it is off) */
        for (unsigned k = 0; k < 3; ++k) for (unsigned i = 0; i < 16; ++i) b[54 + 18 * k + 2 + i] = 64;   /* motion sequencer steps = 0 (stored 64 = centre) */
    }
}
static void notice(const char *text, uint32_t now) { notice_text = text; notice_until = now + 2500U; }
void ms1_app_notify(const char *text) { notice(text, fm1_millis()); }
const char *ms1_app_notice(uint32_t now) { return (notice_text && (int32_t)(notice_until - now) > 0) ? notice_text : NULL; }

/* ---- program handling ---------------------------------------------------------------- */
MS1_SZ static void stage(const uint8_t *p, uint32_t now) {
    memcpy(want, p, MS1_PROG_BYTES);
    want_valid = 1;
    int r = ms1_stage_program(&synth, want);
    if (r == 0) want_valid = 0;
    else if (r == -1) { want_valid = 0; notice("VOCODER NOT SUPPORTED", now); }   /* -2: still pending, poll retries */
}
MS1_SZ void ms1_app_select(unsigned s) {
    uint8_t p[MS1_PROG_BYTES];
    uint32_t now = fm1_millis();
    if (s >= MS1_SLOTS) return;
    if (ms1_store_read(s, p) != 0) { init_program(p); notice("EMPTY SLOT - INIT", now); }
    slot_now = (int)s; modified = 0;
    kheld_clear(); ms1_arp_reset(&synth, &arp); ms1_all_notes_off(&synth);
    stage(p, now);
}
MS1_SZ int ms1_app_save(void) {
    if (slot_now < 0) { notice("NO SLOT - USE STORE", fm1_millis()); return -1; }
    if (ms1_store_write((unsigned)slot_now, ms1_raw_program(&synth)) != 0) { notice("SAVE FAILED", fm1_millis()); return -2; }
    modified = 0; notice("SAVED", fm1_millis());
    return 0;
}
MS1_SZ int ms1_app_store_to(unsigned slot) {
    if (slot >= MS1_SLOTS) return -1;
    if (ms1_store_write(slot, ms1_raw_program(&synth)) != 0) { notice("STORE FAILED", fm1_millis()); return -2; }
    slot_now = (int)slot; modified = 0; notice("STORED", fm1_millis());
    return 0;
}
MS1_SZ int ms1_app_delete(unsigned slot) {
    if (slot >= MS1_SLOTS) return -1;
    if (ms1_store_clear(slot) != 0) { notice("DELETE FAILED", fm1_millis()); return -2; }
    if ((int)slot == slot_now) modified = 1;   /* the edit buffer is no longer backed by a stored program */
    notice("DELETED", fm1_millis());
    return 0;
}
MS1_SZ void ms1_app_init_edit(void) {
    uint8_t p[MS1_PROG_BYTES];
    init_program(p);
    kheld_clear(); ms1_arp_reset(&synth, &arp); ms1_all_notes_off(&synth);
    stage(p, fm1_millis()); modified = 1; notice("INIT PROGRAM", fm1_millis());
}
int ms1_app_slot(void) { return slot_now; }
const uint8_t *ms1_app_program(void) { return ms1_raw_program(&synth); }
int ms1_app_seq_step(unsigned part) { return ms1_seq_step(&synth, part); }
static struct ms1_globals glob;
static struct ms1_clock clk; static uint8_t clk_ext;                          /* clock estimator; 1 while the external clock is in use */
#define CLKQ 64
static volatile uint32_t clk_q[CLKQ]; static volatile uint32_t clk_w, clk_r;   /* realtime events from the MIDI task: status | timestamp << 8 */
float ms1_app_clock_bpm(void) { return clk.bpm; }
int ms1_app_clock_active(void) { return clk_ext; }
static volatile uint8_t midi_ch;   /* 0 = omni, 1..16 */
MS1_SZ static void apply_globals(void) { clk_ext = 0xFF;   /* forces clock_poll to apply the (possibly changed) clock mode */ midi_ch = glob.midiCh; ms1_set_global_pitch(&synth, (float)glob.transpose + (float)glob.tune / 100.f); }
const struct ms1_globals *ms1_app_globals(void) { return &glob; }
MS1_SZ void ms1_app_set_globals(const struct ms1_globals *g) { glob = *g; apply_globals(); ms1_globals_save(&glob); }
unsigned ms1_app_modified(void) { return modified; }
void ms1_app_edit(unsigned off, uint8_t v) { if (off < MS1_PROG_BYTES) { ms1_edit_byte(&synth, off, v); modified = 1; } }
void ms1_app_note(unsigned n, unsigned v) { key_in(n, v); }
MS1_SZ unsigned ms1_app_arp_held(void) {   /* keys the ARP 1/2 graph draws: the arpeggiator's (latched ones included) when it is on, the keys held now when it is off */
    if (ms1_arp_enabled(&synth)) return arp.nHeld;
    unsigned n = 0; for (unsigned i = 0; i < 4; ++i) { uint32_t w = kheld[i]; while (w) { w &= w - 1; ++n; } }
    return n; }
MS1_SZ void ms1_app_all_off(void) { kheld_clear(); ms1_pat_forget(&pat); ms1_pat_forget(&sng); ms1_arp_reset(&synth, &arp); ms1_all_notes_off(&synth); }   /* the pattern (if running) simply plays on with its next step */
MS1_SZ void ms1_app_pat_stop(void) { ms1_pat_stop(&pat, pat_note); ms1_pat_stop(&sng, pat_note); }

/* ---- MIDI input (routing task -> control task ring) ------------------------------------ */
enum { RING = 64 };
static volatile uint32_t ring[RING];
static volatile unsigned ring_w, ring_r;
static volatile int pc_pending = -1;
static void barrier(void) {
#ifndef FM1_HOST_TEST
    __asm__ volatile("csync" ::: "memory");
#endif
}
void ms1_app_midi_in(unsigned source, const uint8_t *m, size_t n) {
    (void)source;
    if (!m || n < 1 || n > 3) return;
    if (m[0] == 0xF8 || m[0] == 0xFA || m[0] == 0xFB || m[0] == 0xFC) {   /* realtime: no channel; keep the arrival time */
        unsigned w = clk_w; if (w - clk_r >= CLKQ) return;
        clk_q[w % CLKQ] = (uint32_t)m[0] | ((fm1_millis() & 0xFFFFFFu) << 8); barrier(); clk_w = w + 1U; return;
    }
    unsigned st = m[0] & 0xF0U;
    if (midi_ch && (unsigned)(m[0] & 15U) != (unsigned)midi_ch - 1U) return;   /* another MIDI channel */
    if (st == 0xC0 && n >= 2) { pc_pending = m[1] & 127; return; }
    if (st == 0xD0 && n >= 2) { unsigned w = ring_w; if (w - ring_r >= RING) return; ring[w % RING] = (uint32_t)m[0] | ((uint32_t)m[1] << 8); barrier(); ring_w = w + 1U; return; }
    if (st != 0x80 && st != 0x90 && st != 0xB0 && st != 0xE0) return;
    if (n < 3) return;
    unsigned w = ring_w;
    if (w - ring_r >= RING) return;                         /* full: drop */
    ring[w % RING] = (uint32_t)m[0] | ((uint32_t)m[1] << 8) | ((uint32_t)m[2] << 16);
    barrier();
    ring_w = w + 1U;
}
MS1_SZ static void drain_midi(void) {
    while (ring_r != ring_w) {
        uint32_t e = ring[ring_r % RING];
        barrier();
        ring_r = ring_r + 1U;
        unsigned st = e & 0xF0U, a = (e >> 8) & 127U, b = (e >> 16) & 127U;
        if (st == 0x90 && b) key_in(a, b);
        else if (st == 0x80 || st == 0x90) key_in(a, 0);
        else if (st == 0xB0 && (a == 123 || a == 120)) { kheld_clear(); ms1_arp_reset(&synth, &arp); ms1_all_notes_off(&synth); }
        else if (st == 0xB0) ms1_control_change(&synth, (uint8_t)a, (uint8_t)b);
        else if (st == 0xE0) ms1_pitch_bend(&synth, (b << 7) | a);
        else if (st == 0xD0) ms1_pressure(&synth, (uint8_t)a);
    }
}

/* ---- SysEx ------------------------------------------------------------------------------
 * 1. Korg MS2000/microKORG "current program data dump" (F0 42 3g 58 40 <data> F7): loaded into the edit buffer.
 * 2. MS-1 command  F0 7D 'M' 'S' '1' cmd arg F7:  cmd 1 = store the edit buffer in slot arg,
 *    cmd 2 = select slot arg, cmd 6 = read the edit buffer (see below), cmd 9 = the edit buffer is an edited copy of slot arg.  The reply is the same frame with cmd | 0x40 on success. */
static uint8_t sx[1024];
static uint8_t dmp_slot = 255, dmp_idx; static unsigned dmp_port;   /* program read-out in progress (SysEx command 8) */
uint8_t ms1_ctl_stream;   /* SysEx command 7: the panel's knob, button and key events are sent on USB MIDI (a browser or PC copy of the FM-2000 follows the real unit) */
static volatile unsigned sx_len;
static uint8_t sx_source;
static volatile unsigned sx_drops;   /* SysEx messages dropped because the previous one was still being handled */
void ms1_app_sysex_in(const uint8_t *m, size_t n) {
    if (!m || n < 6 || n > sizeof sx) { sx_drops++; return; }
    if (sx_len) { sx_drops++; return; }
    sx_source = (uint8_t)fm1_midi_input_source();
    memcpy(sx, m, n);
    barrier();
    sx_len = (unsigned)n;
    fm1_control_request();
}
static void sysex_reply(unsigned cmd, unsigned arg) {
    uint8_t r[8] = {0xF0, 0x7D, 'M', 'S', '1', (uint8_t)cmd, (uint8_t)arg, 0xF7};
    (void)fm1_midi_send_port(sx_source, r, sizeof r);
}
MS1_SZ static void handle_sysex(uint32_t now) {
    unsigned n = sx_len;
    if (!n) return;
    if (sx[0] == 0xF0 && sx[n - 1] == 0xF7) {
        if (n == 8 && sx[1] == 0x7D && sx[2] == 'M' && sx[3] == 'S' && sx[4] == '1') {
            unsigned cmd = sx[5], arg = sx[6];
            if (cmd == 1 && arg < MS1_SLOTS) {
                if (ms1_store_write(arg, want_valid ? want : ms1_raw_program(&synth)) == 0) {   /* a dump that is still waiting to be staged is the newest program */ slot_now = (int)arg; modified = 0; notice("STORED", now); sysex_reply(0x41, arg); }
                else sysex_reply(0x7F, arg);
            } else if (cmd == 2 && arg < MS1_SLOTS) { ms1_app_select(arg); sysex_reply(0x42, arg); }
            else if (cmd == 10) { uint8_t st[4], r[12] = {0xF0, 0x7D, 'M', 'S', '1', 0x4E, 0, 0, 0, 0, 0, 0xF7}; ms1_ui_get_state(st); r[7] = st[0] & 127U; r[8] = st[1] & 127U; r[9] = st[2] & 127U; r[10] = st[3] & 127U; (void)fm1_midi_send_port(sx_source, r, sizeof r); }   /* where the panel is: page, timbre, keyboard octave, last edit page (reply 0x4E) */
            else if (cmd == 9 && arg < MS1_SLOTS) { slot_now = (int)arg; modified = 1; sysex_reply(0x4D, arg); }   /* the edit buffer (just loaded by a program dump) belongs to this slot again, as an edited copy of it */
            else if (cmd == 3) { ms1_set_features(&synth, (uint8_t)arg); if (!(arg & MS1_FEAT_ARP)) ms1_arp_reset(&synth, &arp); sysex_reply(0x43, ms1_features(&synth)); }
            else if (cmd == 4) sysex_reply(0x44, ms1_features(&synth));
            else if (cmd == 5 && arg < MS1_SLOTS) {   /* verify: 21-bit checksum of the stored program (0 = empty) */
                uint8_t p[MS1_PROG_BYTES]; uint32_t sum = 0;
                if (ms1_store_read(arg, p) == 0) { for (unsigned i = 0; i < MS1_PROG_BYTES; i++) sum += (uint32_t)p[i] * (i + 1u); sum = (sum & 0x1FFFFFu) | 0x200000u; }
                else sum = 0;
                uint8_t r[11] = {0xF0, 0x7D, 'M', 'S', '1', 0x45, (uint8_t)arg, (uint8_t)(sum & 127u), (uint8_t)((sum >> 7) & 127u), (uint8_t)((sum >> 14) & 127u), 0xF7};
                (void)fm1_midi_send_port(sx_source, r, sizeof r);
            }
            else if (cmd == 6) {   /* read the edit buffer out for the export page: two program bytes per 11-byte reply (cmd 0x47, arg = index 0..126); arg 127 = checksum (cmd 0x48) */
                const uint8_t *pp = want_valid ? want : ms1_raw_program(&synth);
                if (arg < 127) {
                    const unsigned i = arg * 2u; const uint8_t b0 = pp[i], b1 = i + 1u < MS1_PROG_BYTES ? pp[i + 1u] : 0;
                    uint8_t r[11] = {0xF0, 0x7D, 'M', 'S', '1', 0x47, (uint8_t)arg, (uint8_t)(b0 & 127u), (uint8_t)(b1 & 127u), (uint8_t)((b0 >> 7) | ((b1 >> 7) << 1)), 0xF7};
                    (void)fm1_midi_send_port(sx_source, r, sizeof r);
                } else {
                    uint32_t sum = 0; for (unsigned i = 0; i < MS1_PROG_BYTES; i++) sum += (uint32_t)pp[i] * (i + 1u);
                    sum = (sum & 0x1FFFFFu) | 0x200000u;
                    uint8_t r[11] = {0xF0, 0x7D, 'M', 'S', '1', 0x48, 0, (uint8_t)(sum & 127u), (uint8_t)((sum >> 7) & 127u), (uint8_t)((sum >> 14) & 127u), 0xF7};
                    (void)fm1_midi_send_port(sx_source, r, sizeof r);
                }
            }
            else if (cmd == 8 && arg < MS1_SLOTS) {   /* read a stored program out (bank copy to a browser): 37 chunks of 7 bytes, then 0x4B (1 = done, 0 = empty slot); sent a few per tick by dump_poll */
                uint8_t p[MS1_PROG_BYTES];
                if (ms1_store_read(arg, p) == 0) { dmp_slot = (uint8_t)arg; dmp_idx = 0; dmp_port = sx_source; }
                else { uint8_t r[9] = {0xF0, 0x7D, 'M', 'S', '1', 0x4B, (uint8_t)arg, 0, 0xF7}; (void)fm1_midi_send_port(sx_source, r, sizeof r); }
            }
            else if (cmd == 7) { ms1_ctl_stream = (uint8_t)(arg & 1u); sysex_reply(0x49, ms1_ctl_stream); }   /* controller stream on / off (not stored: off after every power-up) */
#if MS1_USER_WAVES
            else if (cmd == 0x21 && (arg < MS1_WAVES || arg == 127)) {   /* clear uploaded DWGS wave arg (127 = all) */
                int bad = 0;
                if (arg == 127) { for (unsigned i = 0; i < MS1_WAVES && (int)i < ms1_wave_capacity(); i++) { uint8_t t[MS1_WAVE_PAYLOAD]; if (ms1_wave_read(i, t) == 0 && ms1_wave_clear(i) != 0) bad = 1; } }
                else bad = ms1_wave_clear(arg) != 0;
                if (bad) sysex_reply(0x7F, arg); else sysex_reply(0x61, arg);
            }
            else if (cmd == 0x22) {   /* status: capacity and stored waves; arg 1 = write what is queued now */
                if (arg & 1u) { (void)ms1_store_poll(now, 1); (void)ms1_store_poll(now, 1); }
                uint8_t r[9] = {0xF0, 0x7D, 'M', 'S', '1', 0x62, (uint8_t)ms1_wave_capacity(), (uint8_t)ms1_wave_count(), 0xF7};
                (void)fm1_midi_send_port(sx_source, r, sizeof r);
            }
            else if (cmd == 0x23 && arg < MS1_WAVES) {   /* verify: 21-bit checksum of the stored wave (0 = none) */
                uint8_t p[MS1_WAVE_PAYLOAD]; uint32_t sum = 0;
                if (ms1_wave_read(arg, p) == 0) { for (unsigned i = 0; i < MS1_WAVE_PAYLOAD; i++) sum += (uint32_t)p[i] * (i + 1u); sum = (sum & 0x1FFFFFu) | 0x200000u; }
                uint8_t r[11] = {0xF0, 0x7D, 'M', 'S', '1', 0x63, (uint8_t)arg, (uint8_t)(sum & 127u), (uint8_t)((sum >> 7) & 127u), (uint8_t)((sum >> 14) & 127u), 0xF7};
                (void)fm1_midi_send_port(sx_source, r, sizeof r);
            }
            else if ((cmd == 0x24 || cmd == 0x25) && arg < MS1_WAVES) {   /* read back the stored wave in two halves (replies are limited to 128 bytes): 0x24 -> reply 0x64 groups 0..14, 0x25 -> reply 0x65 groups 15..28; each group = 1 MSB byte + 7 data bytes */
                uint8_t p[MS1_WAVE_PAYLOAD + 7], r[128]; memset(p, 0, sizeof p);
                if (ms1_wave_read(arg, p) != 0) sysex_reply(0x7F, arg);
                else {
                    const unsigned g0 = cmd == 0x24 ? 0u : 15u, g1 = cmd == 0x24 ? 15u : (MS1_WAVE_PAYLOAD + 6) / 7;
                    r[0] = 0xF0; r[1] = 0x7D; r[2] = 'M'; r[3] = 'S'; r[4] = '1'; r[5] = (uint8_t)(cmd + 0x40u); r[6] = (uint8_t)arg;
                    for (unsigned g = g0; g < g1; g++) { uint8_t m = 0; for (unsigned j = 0; j < 7; j++) { if (p[g * 7 + j] & 0x80u) m |= (uint8_t)(1u << j); r[7 + (g - g0) * 8 + 1 + j] = p[g * 7 + j] & 127u; } r[7 + (g - g0) * 8] = m; }
                    const unsigned len = 7 + (g1 - g0) * 8 + 1; r[len - 1] = 0xF7; (void)fm1_midi_send_port(sx_source, r, len);
                }
            }
#endif
            else sysex_reply(0x7F, arg);
#if MS1_USER_WAVES
        } else if (n == 7 + 8 * ((MS1_WAVE_PAYLOAD + 6) / 7) + 1 && sx[1] == 0x7D && sx[2] == 'M' && sx[3] == 'S' && sx[4] == '1' && sx[5] == 0x20) {   /* put DWGS wave sx[6]: payload packed 7 bits (MS2000 style) */
            uint8_t pl[MS1_WAVE_PAYLOAD + 7];
            for (unsigned g = 0; g < (MS1_WAVE_PAYLOAD + 6) / 7; g++) { const uint8_t *q = sx + 7 + g * 8; for (unsigned j = 0; j < 7; j++) pl[g * 7 + j] = (uint8_t)((q[1 + j] & 127u) | (((q[0] >> j) & 1u) << 7)); }
            if (sx[6] < MS1_WAVES && ms1_wave_write(sx[6], pl) == 0) sysex_reply(0x60, sx[6]); else sysex_reply(0x7F, sx[6]);
#endif
        } else if (n > 6 && sx[1] == 0x42 && (sx[2] & 0xF0) == 0x30 && sx[3] == 0x58 && sx[4] == 0x40) {
            uint8_t p[MS1_PROG_BYTES];
            if (ms1_bank_extract(sx, n, 0, p)) {
                stage(p, now); slot_now = -1; modified = 1; notice("SYSEX PROGRAM LOADED", now);
                uint32_t sum = 0; for (unsigned i = 0; i < MS1_PROG_BYTES; i++) sum += (uint32_t)p[i] * (i + 1u);
                sum = (sum & 0x1FFFFFu) | 0x200000u;   /* reply cmd 0x46: checksum of the program just accepted (same sum as verify) */
                uint8_t r[11] = {0xF0, 0x7D, 'M', 'S', '1', 0x46, (uint8_t)(sx_drops & 127u), (uint8_t)(sum & 127u), (uint8_t)((sum >> 7) & 127u), (uint8_t)((sum >> 14) & 127u), 0xF7};
                (void)fm1_midi_send_port(sx_source, r, sizeof r);
            }
            else notice("BAD SYSEX", now);
        }
    }
    sx_len = 0;
}

/* ---- control task --------------------------------------------------------------------- */
MS1_SZ void ms1_app_init(void) {
    ms1_init(&synth, RATE); ms1_wave_hook = ms1_wave_read; ms1_arp_init(&arp); ms1_pat_init(&pat); ms1_pat_init(&sng);
    if (ms1_song_load(&song) != 0) { memset(&song, 0, sizeof song); song.len = 1; memset(song.reps, 1, sizeof song.reps); }   /* no song stored: one entry, slot 1, once */
    song_saved = song; song_mod = 0; sp_pos = sp_rep = 0;
    pat_load_slot(song.cur);   /* the slot edited last: its saved pattern, or an empty one */
    (void)ms1_globals_load(&glob); apply_globals();
    ms1_fx_attach(&synth.fx, malloc(MS1_FX_BYTES), MS1_FX_BYTES);   /* delay memory from the heap, not from the linked image; NULL leaves the effects off */
    ready = 1;
    ring_w = ring_r = 0; sx_len = 0; pc_pending = -1; clk_w = clk_r = 0; ms1_clock_init(&clk);
    ms1_app_select(0);
}
MS1_SZ static void clock_poll(uint32_t now) {
    while (clk_r != clk_w) {
        const uint32_t e = clk_q[clk_r % CLKQ]; clk_r++;
        const unsigned st = e & 255U;
        if (st == 0xF8) {
            ms1_clock_pulse(&clk, e >> 8, now);
            if (clk_ext) { ms1_arp_clock(&synth, &arp, now); ms1_clock_tick(&synth, clk.run); }
        } else if (st == 0xFA) { clk.run = 1; ms1_arp_clock_start(&synth, &arp); if (clk_ext) (void)ms1_sync_timbre(&synth, 2); }
        else if (st == 0xFB) { clk.run = 1; ms1_arp_clock_run(&synth, &arp, 1); }
        else { clk.run = 0; ms1_arp_clock_run(&synth, &arp, 0); }
    }
    const int want = glob.clock == 1 || (glob.clock == 2 && ms1_clock_present(&clk, now));
    if (want != clk_ext || (want && clk.bpm != synth.tempoExt)) {
        clk_ext = (uint8_t)want;
        ms1_set_tempo_ext(&synth, want ? clk.bpm : 0.f);
        ms1_arp_ext(&synth, &arp, want, clk.bpm);
    }
    ms1_clock_lock(&synth, clk_ext && clk.run && ms1_clock_present(&clk, now));
}
MS1_SZ static void dump_poll(void) {   /* sends the program asked for with command 8: up to 6 chunks of 7 bytes per tick, a failed send is repeated on the next tick */
    if (dmp_slot >= MS1_SLOTS) return;
    uint8_t p[MS1_PROG_BYTES];
    if (ms1_store_read(dmp_slot, p) != 0) { dmp_slot = 255; return; }
    for (unsigned n = 0; n < 6; ++n) {
        if (dmp_idx < 37) {
            uint8_t r[17] = {0xF0, 0x7D, 'M', 'S', '1', 0x4A, dmp_slot, dmp_idx}, h = 0;
            for (unsigned w = 0; w < 7; ++w) { const unsigned i = dmp_idx * 7u + w; const uint8_t b = i < MS1_PROG_BYTES ? p[i] : 0; h |= (uint8_t)((b >> 7) << w); r[9 + w] = b & 127u; }
            r[8] = h; r[16] = 0xF7;
            if (fm1_midi_send_port(dmp_port, r, sizeof r) != 0) return;
            ++dmp_idx;
        } else {
            uint8_t r[9] = {0xF0, 0x7D, 'M', 'S', '1', 0x4B, dmp_slot, 1, 0xF7};
            if (fm1_midi_send_port(dmp_port, r, sizeof r) == 0) dmp_slot = 255;
            return;
        }
    }
}
MS1_SZ void ms1_app_poll(uint32_t now) {
    drain_midi();
    dump_poll();
    clock_poll(now);
    handle_sysex(now);
    if (pc_pending >= 0) { int s = pc_pending; pc_pending = -1; ms1_app_select((unsigned)s); }
    if (want_valid && ms1_stage_program(&synth, want) == 0) want_valid = 0;
    ms1_control_tick(&synth);
    ms1_pat_tick(&pat, now, pat_note); ms1_pat_tick_w(&sng, now, pat_note, song_wrap);
    const uint8_t running = pat.run || sng.run;
    ms1_pattern_hold(running);   /* no flash write for patterns and the song while one plays; they are saved once it stops */
    if ((int32_t)(now - pat_chk) >= 50) {
        uint8_t r[MS1_PAT_BYTES]; pat_chk = now; ms1_pat_pack(&pat, r);
        pat_mod = memcmp(r, pat_saved, sizeof r) != 0;
        if (pat_mod && glob.patAuto && !running) { memcpy(pat_saved, r, sizeof r); ms1_pattern_save(pat_slot, r); pat_mod = 0; }   /* automatic: queued, written 0.8 s after the last change */
        song_mod = memcmp(&song, &song_saved, offsetof(struct ms1_song, cur)) != 0;   /* the slot being edited is stored with the song but does not count as a change */
        if ((song_mod || song.cur != song_saved.cur) && glob.patAuto && !running) { song_saved = song; ms1_song_save(&song); song_mod = 0; }
    }
    if (ms1_features(&synth) & MS1_FEAT_ARP) ms1_arp_tick(&synth, &arp, now);
    ms1_store_poll(now, 0);
}

/* ---- hooks the sealed engine library expects from the application ------------------------
 * The instrument/sequencer/project parts of the original application are not part of MS-1,
 * so these do nothing.  Those in SRAM are called from the library's audio path. */
void groove_fm_library_init(void) {}
FM1_AUDIO_CODE void groove_fm_program(uint8_t patch[156], unsigned program) { (void)program; for (unsigned i = 0; i < 156; ++i) patch[i] = 0; }
FM1_AUDIO_CODE unsigned groove_midi_mode(unsigned track) { (void)track; return 0; }
FM1_AUDIO_CODE void groove_midi_note(unsigned track, unsigned note, unsigned velocity) { (void)track; (void)note; (void)velocity; }
FM1_AUDIO_CODE void groove_midi_track_reset(unsigned track) { (void)track; }
FM1_AUDIO_CODE void groove_midi_transport(unsigned owner, uint8_t status) { (void)owner; (void)status; }
FM1_AUDIO_CODE void groove_midi_clock(unsigned owner, unsigned tempo) { (void)owner; (void)tempo; }
void groove_midi_clock_reset(void) {}
void groove_midi_init(void) {}
void groove_midi_poll(void) {}
void groove_midi_panic(void) {}
void groove_project_init(void) {}
void groove_project_poll(void) {}
void groove_project_metadata(const void *project) { (void)project; }
void groove_project_name(char name[13]) { memcpy(name, "MS-1        ", 12); name[12] = 0; }
static uint32_t project_scratch[1024 + 16];   /* 4064+ bytes, in case the library ever asks for it */
void *groove_project_scratch(void) { return project_scratch; }
void groove_samples_init(void) {}
void groove_samples_poll(void) {}
void groove_transfer_init(void) {}
void groove_transfer_poll(void) {}

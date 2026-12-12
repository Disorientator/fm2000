/* MS-1 front panel: 240x240 text display, encoders, buttons and keys.  Written for this project.
 * Layout from the measured controls (ms1_controls.py):
 *   SELECT program +-1   PRESETS bank +-16 (the step cursor on the SEQ step editor and pattern pages)   ALGORITHM page   KNOB1-4 the four parameters on screen   MASTER output level
 *   EDIT filter/osc  ENV filter/amp EG  LFO  FX delay-mod/EQ  (press again for the next page)  SEL program pages (hold: timbre 1/2)  HOME page 1
 *   SAVE store (press twice)  OCT-/OCT+  PLAY/STOP all notes off   ARP / SEQ short press on/off, hold 0.5 s for their settings pages  GLO system/global pages, hold 0.5 s for the signal path  REC unassigned   keys F3..G5 */
#include "ms1_app.h"
#include "ms1_scene.h"
#include "ms1_pat.h"
#include "ms1_math.h"
#include "fm1.h"
#include "fm1_device.h"
#include "../version.h"
#include <string.h>
#include "ms1_size.h"

enum { ROWS = 15, CELL_H = 16 };   /* the screen is sent as 15 bands of 16 rows */
#define COL_RED 0xF800
#define COL_GREEN 0x07E0
#define COL_GREY 0xAD55

#define MS1_SHOWN_VERSION "1.3.2"
static uint16_t dirty_rows;
static uint8_t splash_on; static uint32_t splash_t0, splash_ms;   /* power-up splash, about 1.5 s; any button or key skips it */
static uint16_t band[FM1_SCREEN_WIDTH * CELL_H] __attribute__((aligned(32)));
/* Graphical pages: drawn by scene_draw() band by band.  Only the FILTER page for now; every other page stays text. */
static struct view next_v, shown_v;


/* One editable value.  Plain byte: offset (per timbre, or program byte when is_abs).  is_abs 2 = 16-bit big-endian at offset, offset+1.
 * is_signed 1 = stored +64, 2 = two's complement.  mask != 0 = bit field (value = (byte >> shift) & mask).  add shifts the shown number (1-based
 * lists); names, when present, shows text instead of the number. */
struct param { uint8_t offset, is_signed, is_abs; uint16_t hi; uint8_t shift, mask; int8_t add; const char *const *names; };
static const char *const arp_types[6] = {"UP", "DOWN", "ALT1", "ALT2", "RANDOM", "TRIGGER"};
static const char *const arp_targets[3] = {"BOTH", "TIMBRE1", "TIMBRE2"};
static const char *const arp_res[6] = {"1/24", "1/16", "1/12", "1/8", "1/6", "1/4"};
static const char *const seq_types[4] = {"FORWARD", "REVERSE", "ALT1", "ALT2"};
static const char *const seq_sync[3] = {"OFF", "TIMBRE", "VOICE"};
static const char *const lane_targets[31] = {"NONE", "PITCH", "STEP LEN", "PORTA", "O1 CTL1", "O1 CTL2", "O2 SEMI", "O2 TUNE", "O1 LEVEL", "O2 LEVEL", "NOISE LV", "CUTOFF", "RESO", "EG1 INT", "KEY TRK", "AMP LVL", "PAN",
    "EG1 ATK", "EG1 DEC", "EG1 SUS", "EG1 REL", "EG2 ATK", "EG2 DEC", "EG2 SUS", "EG2 REL", "LFO1 FRQ", "LFO2 FRQ", "PATCH1", "PATCH2", "PATCH3", "PATCH4"};
static const char *const filter_names[4] = {"24LPF", "12LPF", "12BPF", "12HPF"};
static const char *const dly_types[3] = {"STEREO", "CROSS", "L/R"};
static const char *const mfx_types[3] = {"CHO/FLG", "ENSMBL", "PHASER"};
static const char *const sync_fracs[15] = {"1/32", "1/24", "1/16", "1/12", "3/32", "1/8", "1/6", "3/16", "1/4", "1/3", "3/8", "1/2", "2/3", "3/4", "1/1"};
static const char *const osc1_waves[7] = {"SAW", "PULSE", "TRIANGLE", "SINE", "FORMANT", "DWGS", "NOISE"};
static const char *const osc2_waves[3] = {"SAW", "SQUARE", "TRIANGLE"};
static const char *const osc2_mods[4] = {"OFF", "RING", "SYNC", "RING+SYN"};
static const char *const lfo1_waves[4] = {"SAW", "SQUARE", "TRIANGLE", "S&H"};
static const char *const lfo2_waves[4] = {"SAW", "SQUARE", "SINE", "S&H"};
static const char *const lfo_notes[15] = {"1/1", "3/4", "2/3", "1/2", "3/8", "1/3", "1/4", "3/16", "1/6", "1/8", "3/32", "1/12", "1/16", "1/24", "1/32"};
static const char *const on_off[2] = {"OFF", "ON"};
struct hbtn { uint32_t t; uint8_t on, held; };
/* One button with a short press and a hold: returns 1 once when the hold time is reached (button still down), 2 on release after a short press, else 0. */
#define HOLD_MS 500U   /* ARP / SEQ / SAVE: hold time that opens their settings pages */
MS1_SZ static int hbtn_step(struct hbtn *h, unsigned bit, uint32_t buttons, uint32_t pressed, uint32_t prev, uint32_t now) {
    const uint32_t m = 1U << bit; int r = 0;
    if (pressed & m) { h->t = now; h->on = 1; h->held = 0; }
    if (h->on && (buttons & m) && !h->held && (int32_t)(now - h->t - HOLD_MS) >= 0) { h->held = 1; r = 1; }
    if (h->on && (~buttons & prev & m)) { h->on = 0; if (!h->held) r = 2; }
    return r;
}
#define PAGE_MODE 22     /* SEL: program mode (single/split/layer), voice split, split point */
#define PAGE_VOICE 23    /* then voice assign / trigger / priority / unison detune, and tune / bend / transpose / vibrato (24) */
#define PAGE_VPATCH 25   /* hold EDIT: virtual patches 1-4 (25-28) */
#define PAGE_PAT 29      /* REC: the pattern player (a note roll of up to 64 steps for auditioning a patch) */
#define PAGE_SONG 30     /* REC again: the song (a chain of pattern slots with repeats); REC toggles between the pattern and the song */
#define PAGE_PATH 31     /* hold GLO: the signal path, 31 = audio path, 32 = modulation (ALGORITHM switches) */
#define NPAGES 34
#define PAGE_HOME 33   /* HOME: the scope / the spectrum (HOME again or ALGORITHM switches the view) */
static uint16_t fps_cnt, fps_home, polls_cnt, polls_home, bands_cnt, bands_home;   /* screen frames completed per second (the value from the last time HOME was shown is listed on the system page) */
#define PAGE_NAME 20     /* hold SAVE: program name editor */
#define PAGE_MANAGE 21   /* hold SAVE: store to / delete / init */
#define PAGE_GLOBAL 18   /* GLO: MIDI channel, master tune, transpose */
#define PAGE_SYSTEM 19   /* GLO: peak DSP load, overruns, firmware version (read only) */
#define PAGE_STEPS 17   /* the SEQ step editor (custom screen, white keys select the step) */
static const char *const vp_src[8] = {"EG 1", "EG 2", "LFO 1", "LFO 2", "VELOCITY", "KEYBOARD", "BEND", "MOD WHEEL"};
static const char *const vp_dst[8] = {"PITCH", "OSC2 PITCH", "O1 CTL 1", "NOISE LVL", "CUTOFF", "AMP LEVEL", "PAN", "LFO2 FREQ"};
static const char *const clock_names[3] = {"INTERNAL", "EXTERNAL", "AUTO"};
static const char *const trig_names[2] = {"SINGLE", "MULTI"};
static const char *const prio_names[3] = {"LAST", "LOW", "HIGH"};
static const char *const pmode_names[3] = {"SINGLE", "SPLIT", "LAYER"};
static const char *const tvoice_names[3] = {"1 + 3", "2 + 2", "3 + 1"};
static const char *const assign_names[4] = {"MONO", "POLY", "UNISON", "----"};
static const struct page { const char *title; const struct param *p; unsigned n; } pages[NPAGES] = {   /* p points at exactly n parameters (custom pages have none) */
    /* 0-5  EDIT button: oscillators, mixer, filter, key/velocity, amp */
    {"OSC 1",       (const struct param[]){{7, 0, 0, 6, 0, 7, 0, osc1_waves}, {8, 0, 0, 127}, {9, 0, 0, 127}, {10, 0, 0, 63, 0, 63}}, 4},
    {"OSC 2",       (const struct param[]){{12, 0, 0, 2, 0, 3, 0, osc2_waves}, {12, 0, 0, 3, 4, 3, 0, osc2_mods}, {13, 1, 0, 24}, {14, 1, 0, 63}}, 4},
    {"MIXER/PORTA", (const struct param[]){{16, 0, 0, 127}, {17, 0, 0, 127}, {18, 0, 0, 127}, {15, 0, 0, 127, 0, 127}}, 4},
    /* 3-5  still under EDIT: filter, key/velocity, amp */
    {"FILTER",      (const struct param[]){{20, 0, 0, 127}, {21, 0, 0, 127}, {22, 1, 0, 63}, {19, 0, 0, 3, 0, 3, 0, filter_names}}, 4},
    {"KEY/VELOCITY", (const struct param[]){{24, 1, 0, 63}, {23, 1, 0, 63}, {29, 1, 0, 63}, {28, 1, 0, 63}}, 4},
    {"AMP",         (const struct param[]){{25, 0, 0, 127}, {26, 1, 0, 63}, {27, 0, 0, 1, 6, 1, 0, on_off}, {27, 0, 0, 1, 0, 1, 0, on_off}}, 4},
    /* 6-7  ENV button */
    {"FILTER EG",   (const struct param[]){{30, 0, 0, 127}, {31, 0, 0, 127}, {32, 0, 0, 127}, {33, 0, 0, 127}}, 4},
    {"AMP EG",      (const struct param[]){{34, 0, 0, 127}, {35, 0, 0, 127}, {36, 0, 0, 127}, {37, 0, 0, 127}}, 4},
    /* 8-9  LFO button */
    {"LFO 1",       (const struct param[]){{38, 0, 0, 3, 0, 3, 0, lfo1_waves}, {38, 0, 0, 2, 4, 3, 0, seq_sync}, {40, 0, 0, 1, 7, 1, 0, on_off}, {38, 0, 4, 127}}, 4},
    {"LFO 2",       (const struct param[]){{41, 0, 0, 3, 0, 3, 0, lfo2_waves}, {41, 0, 0, 2, 4, 3, 0, seq_sync}, {43, 0, 0, 1, 7, 1, 0, on_off}, {41, 0, 4, 127}}, 4},
    /* 10-12  FX button */
    {"DELAY",       (const struct param[]){{22, 0, 1, 2, 0, 0, 0, dly_types}, {19, 0, 1, 1, 7, 1, 0, on_off}, {20, 0, 3, 127}, {21, 0, 1, 127}}, 4},
    {"MOD FX",      (const struct param[]){{25, 0, 1, 2, 0, 0, 0, mfx_types}, {23, 0, 1, 127}, {24, 0, 1, 127}}, 3},
    {"EQ",          (const struct param[]){{26, 0, 1, 29}, {27, 1, 1, 63}, {28, 0, 1, 29}, {29, 1, 1, 63}}, 4},
    /* 13-14  hold ARP */
    {"ARP 1/2",     (const struct param[]){{30, 0, 2, 300}, {33, 0, 1, 5, 0, 15, 0, arp_types}, {33, 0, 1, 3, 4, 3, 1}, {34, 0, 1, 100}}, 4},
    {"ARP 2/2",     (const struct param[]){{35, 0, 1, 5, 0, 0, 0, arp_res}, {36, 2, 1, 100}, {32, 0, 1, 1, 6, 1, 0, on_off}, {32, 0, 1, 2, 4, 3, 0, arp_targets}}, 4},
    /* 15-17  hold SEQ */
    {"SEQ 1/2",     (const struct param[]){{52, 0, 0, 15, 0, 15, 0}, {53, 0, 0, 15, 4, 15, 1}, {53, 0, 0, 3, 2, 3, 0, seq_types}, {53, 0, 0, 2, 0, 3, 0, seq_sync}}, 4},
    {"SEQ 2/2",     (const struct param[]){{52, 0, 0, 1, 6, 1, 0, on_off}, {54, 0, 0, 30, 0, 0, 0, lane_targets}, {72, 0, 0, 30, 0, 0, 0, lane_targets}, {90, 0, 0, 30, 0, 0, 0, lane_targets}}, 4},
    {"SEQ STEPS", 0, 0},
    /* 18-19  GLO button */
    {"GLO 1/2 GLOBAL", 0, 0},
    {"GLO 2/2 SYSTEM", 0, 0},
    /* 20-21  hold SAVE */
    {"PROGRAM 1/2 NAME", 0, 0},
    {"PROGRAM 2/2 MANAGE", 0, 0},
    /* 22-24  SEL */
    {"PROGRAM MODE", (const struct param[]){{16, 0, 1, 2, 4, 3, 0, pmode_names}, {16, 0, 1, 2, 6, 3, 0, tvoice_names}, {18, 0, 1, 127}}, 3},
    {"VOICE 1/2",   (const struct param[]){{1, 0, 0, 2, 6, 3, 0, assign_names}, {1, 0, 0, 1, 3, 1, 0, trig_names}, {1, 0, 0, 2, 0, 3, 0, prio_names}, {2, 0, 0, 99}}, 4},
    {"VOICE 2/2",   (const struct param[]){{3, 1, 0, 50}, {4, 1, 0, 12}, {5, 1, 0, 24}, {6, 1, 0, 63}}, 4},
    /* 25-28  hold EDIT: virtual patches */
    {"VIRTUAL PATCH 1", (const struct param[]){{44, 0, 0, 7, 0, 15, 0, vp_src}, {44, 0, 0, 7, 4, 7, 0, vp_dst}, {45, 1, 0, 63}}, 3},
    {"VIRTUAL PATCH 2", (const struct param[]){{46, 0, 0, 7, 0, 15, 0, vp_src}, {46, 0, 0, 7, 4, 7, 0, vp_dst}, {47, 1, 0, 63}}, 3},
    {"VIRTUAL PATCH 3", (const struct param[]){{48, 0, 0, 7, 0, 15, 0, vp_src}, {48, 0, 0, 7, 4, 7, 0, vp_dst}, {49, 1, 0, 63}}, 3},
    {"VIRTUAL PATCH 4", (const struct param[]){{50, 0, 0, 7, 0, 15, 0, vp_src}, {50, 0, 0, 7, 4, 7, 0, vp_dst}, {51, 1, 0, 63}}, 3},
    /* 29  REC */
    {"PATTERN", 0, 0},
    /* 30  REC, second click */
    {"SONG", 0, 0},
    /* 31-32  hold GLO */
    {"SIGNAL PATH 1/2", 0, 0},
    {"SIGNAL PATH 2/2", 0, 0},
    /* 33  HOME */
    {"HOME", 0, 0},
};
/* Keyboard layout (measured): the 27 keys are a chromatic F3..G5, so the 16 lower "white" keys are indices 0,2,4,6,7,9,11,12,14,16,18,19,21,23,24,26 and the 11 upper "black" keys are the rest. */
static const char *const prog_actions[3] = {"STORE TO", "DELETE", "INIT"};
static const char name_chars[] = " !#%()*+-./0123456789:<=>?ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static unsigned name_pos, dest_slot, prog_action;
static uint8_t last_pat_note = 60;   /* pitch the next OCT+ (record mode) adds: the note entered or edited last */
static uint8_t rec_on;   /* pattern record mode: holding REC switches it on and off; while on, keys enter notes, OCT- deletes the note on the cursor step and moves on, OCT+ adds one (red PAT); it ends when the page is left */
static unsigned roll_base = 48;   /* pattern roll: lowest note shown (a C), scrolls by octaves to follow the note being edited */
MS1_SZ static unsigned slot_step(unsigned slot, int d) { return (unsigned)(((int)slot + d) % MS1_PAT_SLOTS + MS1_PAT_SLOTS) % MS1_PAT_SLOTS; }   /* a pattern slot moved by d (a fast turn moves several), wrapping */
static unsigned sel_pat, sel_step, sel_lane, sel_song;   /* sel_song: the song entry under the cursor */
static int led_play_prev = -3; static uint32_t pat_led;   /* pat_led: the keys lit for the sounding pattern notes */
MS1_SZ static void roll_follow(unsigned n) {   /* scroll the roll by whole octaves until note n is inside the two shown octaves */
    if (!n) return;
    if (n < roll_base) roll_base = n / 12U * 12U;
    else if (n > roll_base + 23U) roll_base = n / 12U * 12U - 12U;
    if (roll_base < 36U) roll_base = 36U; else if (roll_base > 96U) roll_base = 96U;
}
static uint32_t pat_hold;   /* until this time the roll stays on the cursor's page; after it a running pattern's roll follows the playing step */
MS1_SZ static unsigned pat_span(void) { return ((unsigned)ms1_app_pat()->steps + 15U) & ~15U; }   /* the cursor runs over whole pages of 16 steps */
MS1_SZ static void pat_goto(int to, uint32_t now) {   /* move the cursor (wrapping over the pages) and keep the roll on it for a while */
    const int n = (int)pat_span(); to %= n; if (to < 0) to += n;
    sel_pat = (unsigned)to; pat_hold = now + 3000U; roll_follow(ms1_app_pat()->note[sel_pat]);
}
static const char *const mode_names[4] = {"SINGLE", "SPLIT", "LAYER", "VOCODR"};

static unsigned page_i = PAGE_HOME, timbre, octave_shift = 2;   /* 2 = centre of 0..4 */
static uint32_t prev_buttons, prev_keys, last_stats, armed_until;
static uint8_t key_note[27];
static unsigned state_dirty = 1;
static unsigned boot_done;
static unsigned stat_peak_pct, stat_over, stat_over_raw;
static uint32_t over_seen_at;   /* when the overrun count last rose (the main screen shows a red OVR for 5 s after) */
static const char *last_notice;
static uint32_t tflash_t; static uint8_t tflash_on;   /* the timbre label shows in the notice colour for 2 s after SEL switched the timbre */

MS1_SZ static char *num(char *o, int v, unsigned width, int plus) {
    char t[12]; unsigned n = 0; unsigned neg = v < 0; unsigned u = (unsigned)(neg ? -v : v);
    do { t[n++] = (char)('0' + u % 10U); u /= 10U; } while (u);
    unsigned len = n + (neg || plus);
    while (len++ < width) *o++ = ' ';
    if (neg) *o++ = '-'; else if (plus) *o++ = '+';
    while (n) *o++ = t[--n];
    return o;
}
MS1_SZ static char *note_name(char *o, int n) {   /* MIDI note -> "C#4" (C4 = 60) */
    static const char nn[] = "C C#D D#E F F#G G#A A#B ";
    *o++ = nn[(n % 12) * 2]; if (nn[(n % 12) * 2 + 1] != ' ') *o++ = nn[(n % 12) * 2 + 1];
    return num(o, n / 12 - 1, 0, 0);
}
MS1_SZ static void slot_name(char out[4], int slot) {
    if (slot < 0) { memcpy(out, "SYX", 4); return; }
    out[0] = (char)('A' + (slot >> 4)); out[1] = (char)('0' + ((slot & 15) + 1) / 10); out[2] = (char)('0' + ((slot & 15) + 1) % 10); out[3] = 0;
}
/* Dynamic rows: delay time (a number, or a note fraction when tempo sync is on) and LFO frequency (a number, or a note when BPM sync is on). */
static const struct param dly_time_free = {20, 0, 1, 127, 0, 0, 0, 0};
static const struct param dly_time_sync = {19, 0, 1, 14, 0, 15, 0, sync_fracs};
static const struct param lfo_free[2] = {{39, 0, 0, 127, 0, 0, 0, 0}, {42, 0, 0, 127, 0, 0, 0, 0}};
static const struct param lfo_note[2] = {{40, 0, 0, 14, 0, 31, 0, lfo_notes}, {43, 0, 0, 14, 0, 31, 0, lfo_notes}};
MS1_SZ static const struct param *resolve(const struct param *pr, const uint8_t *p, const uint8_t *t) {
    if (pr->is_abs == 3) return (p[19] & 0x80) ? &dly_time_sync : &dly_time_free;
    if (pr->is_abs == 4) { const unsigned k = pr->offset == 38 ? 0U : 1U; return (t[40 + 3 * k] & 0x80) ? &lfo_note[k] : &lfo_free[k]; }
    return pr;
}
MS1_SZ static int param_lo(const struct param *pr) { return pr->is_abs == 2 ? 20 : pr->is_signed == 2 ? -(int)pr->hi : (pr->is_signed == 1 ? -(pr->hi < 63 ? (int)pr->hi : 63) : 0); }
MS1_SZ static int param_get(const struct param *pr, const uint8_t *p, const uint8_t *t) {
    const uint8_t *src = pr->is_abs ? p : t;
    int v;
    if (pr->is_abs == 2) v = (src[pr->offset] << 8) | src[pr->offset + 1];
    else if (pr->mask) v = (src[pr->offset] >> pr->shift) & pr->mask;
    else v = src[pr->offset];
    if (pr->is_signed == 1) v -= 64; else if (pr->is_signed == 2) v = (int8_t)v;
    if (v > pr->hi) v = pr->hi;
    if (v < param_lo(pr)) v = param_lo(pr);
    return v;
}
MS1_SZ static unsigned band_mask(int y0, int y1) { unsigned m = 0; for (int b = y0 / 16; b <= (y1 - 1) / 16 && b < 15; ++b) m |= 1U << b; return m; }
MS1_SZ static unsigned gfx_dirty(const struct view *a, const struct view *b) {   /* bands whose content differs */
    unsigned m = 0;
    if (a->kind != b->kind || a->graph != b->graph || ((a->kind || a->graph) && memcmp(a->title, b->title, sizeof a->title))) return 0x7FFFU;
    if (a->kind == 5) return (a->sel != b->sel || a->pen != b->pen || a->phl != b->phl || memcmp(a->pv, b->pv, sizeof a->pv)) ? 0x7FFFU : 0U;   /* signal path: the whole screen, nothing else is shown */
    if (memcmp(a->slot, b->slot, sizeof a->slot) || memcmp(a->mode, b->mode, sizeof a->mode) || memcmp(a->name, b->name, sizeof a->name) || a->ovr != b->ovr) m |= band_mask(0, 48);
    if (a->kind == 1 || a->kind == 3) {
        if (memcmp(a->rows, b->rows, sizeof a->rows) || memcmp(a->hint, b->hint, sizeof a->hint) || memcmp(a->edname, b->edname, sizeof a->edname) || a->sel != b->sel) m |= band_mask(52, 206);
        if (memcmp(a->notice, b->notice, sizeof a->notice)) m |= band_mask(201, 222);
    } else if (a->kind == 2 || a->kind == 4) {
        if (memcmp(a->sv, b->sv, sizeof a->sv) || memcmp(a->plen, b->plen, sizeof a->plen) || memcmp(a->poff, b->poff, sizeof a->poff) || a->sstep != b->sstep || a->splay != b->splay) m |= band_mask(52, 158);
        for (unsigned i = 0; i < 4; ++i) if (memcmp(&a->k[i], &b->k[i], sizeof a->k[i])) m |= band_mask(158, 201);
        if (memcmp(a->notice, b->notice, sizeof a->notice)) m |= band_mask(201, 222);
    } else if (a->graph) {
        unsigned pic = band_mask(52, 158);   /* the picture box; HOME sends only the rows its drawing can touch: the spectrum area, or the span the scope trace covers (old and new) */
        if (a->graph == 18 && a->ftype == b->ftype) {
            if (a->ftype) pic = band_mask(HOME_SPEC_TOP, HOME_SPEC_BOT);
            else { int lo = 127, hi = -127; for (unsigned i = 0; i < 112U; ++i) { const int p = a->wave[i], q = b->wave[i]; if (p < lo) lo = p; if (q < lo) lo = q; if (p > hi) hi = p; if (q > hi) hi = q; }
                   pic = band_mask(104 - HOME_AMP * hi / 127 - 3, 104 - HOME_AMP * lo / 127 + 5); }
        }
        if (a->ftype != b->ftype || a->fcut != b->fcut || a->fres != b->fres || a->fegi != b->fegi || memcmp(a->gp, b->gp, sizeof a->gp) || (a->graph == 18 && (memcmp(a->wave, b->wave, sizeof a->wave))) || (a->graph == 12 && (strcmp(a->k[0].text, b->k[0].text) || strcmp(a->k[1].text, b->k[1].text)))) m |= pic;
        for (unsigned i = 0; i < 4; ++i) if (memcmp(&a->k[i], &b->k[i], sizeof a->k[i])) m |= band_mask(158, 201);
        if (memcmp(a->title, b->title, sizeof a->title) || memcmp(a->notice, b->notice, sizeof a->notice)) m |= band_mask(201, 222);
    } else if (a->kind == 6) {
        if (memcmp(a->pv, b->pv, sizeof a->pv) || memcmp(a->rows, b->rows, sizeof a->rows) || memcmp(a->sv, b->sv, sizeof a->sv) || a->sel != b->sel || a->splay != b->splay) m |= band_mask(52, 158);
        for (unsigned i = 0; i < 4; ++i) if (memcmp(&a->k[i], &b->k[i], sizeof a->k[i])) m |= band_mask(158, 201);
        if (memcmp(a->title, b->title, sizeof a->title) || memcmp(a->notice, b->notice, sizeof a->notice)) m |= band_mask(201, 222);
    } else {
        if (memcmp(a->title, b->title, sizeof a->title) || memcmp(a->notice, b->notice, sizeof a->notice)) m |= band_mask(201, 222);
        for (unsigned i = 0; i < 4; ++i)
            if (memcmp(&a->k[i], &b->k[i], sizeof a->k[i])) m |= i < 2 ? band_mask(68, 120) : band_mask(128, 180);   /* label .. value text bottom (the values reach y 115 and 175) */
    }
    if (memcmp(a->timbre, b->timbre, sizeof a->timbre) || a->tflash != b->tflash || memcmp(a->voice, b->voice, sizeof a->voice) || a->arp_on != b->arp_on || a->seq_on != b->seq_on || a->pat_on != b->pat_on || memcmp(a->oct, b->oct, sizeof a->oct)) m |= band_mask(222, 240);
    return m;
}
MS1_SZ static void nice(char *t) {   /* SAW -> Saw, MOD WHEEL -> Mod Wheel; names with digits or symbols (24LPF, S&H, 1/4) stay as they are */
    for (const char *s = t; *s; ++s) if (!((*s >= 'A' && *s <= 'Z') || *s == ' ')) return;
    for (char *s = t + 1; *s; ++s) if (*s != ' ' && s[-1] != ' ') *s = (char)(*s + 32);
}
MS1_SZ static void put_row(struct view *v, const char *label, const char *val, uint16_t col) {
    struct vrow *r = &v->rows[v->nrows++]; r->label = label; strncpy(r->val, val, sizeof r->val - 1); r->col = col;
}
MS1_SZ static void gfx_custom(struct view *v, const uint8_t *p, const uint8_t *t, uint32_t now) {   /* the step editor, GLO and SAVE screens */
    char b[16], *o;
    if (page_i == PAGE_STEPS) {
        const uint8_t *q = t + 54 + 18 * sel_lane;
        const int val = (int)(q[2 + sel_step] & 127) - 64;
        v->kind = 2; v->sstep = (int)sel_step; v->splay = ms1_app_seq_step(timbre);
        for (unsigned k = 0; k < 16; ++k) { int sv = (int)(q[2 + k] & 127) - 64; v->sv[k] = (int8_t)(sv < -63 ? -63 : sv > 63 ? 63 : sv); }
        o = v->title; memcpy(o, "SEQ STEP ", 9); o += 9; o = num(o, (int)sel_step + 1, 0, 0); *o = 0;
        v->k[0].label = "Value"; v->k[0].v = (float)(val + 63) / 126.f; v->k[0].bipolar = 1; o = v->k[0].text; o = num(o, val, 0, 1); *o = 0;
        v->k[1].label = "Lane"; v->k[1].v = (float)sel_lane / 2.f; o = v->k[1].text; o = num(o, (int)sel_lane + 1, 0, 0); *o = 0;
        v->k[2].label = "Smooth"; v->k[2].is_name = 1; v->k[2].v = (q[1] & 1) ? 0.f : 1.f; strcpy(v->k[2].text, (q[1] & 1) ? "Off" : "On");
        v->k[3].label = "Target"; v->k[3].is_name = 1; { const unsigned ti = q[0] > 30 ? 0U : q[0]; v->k[3].v = (float)ti / 30.f; strncpy(v->k[3].text, lane_targets[ti], sizeof v->k[3].text - 1); nice(v->k[3].text); }
    } else if (page_i == PAGE_PAT) {
        const struct ms1_pat *pt = ms1_app_pat();
        const int base = (int)roll_base, n = pt->note[sel_pat & 63];
        const int play = ms1_app_play_step();   /* the step of this pattern that sounds now (-1 none) */
        const unsigned pg = (play >= 0 && (int32_t)(now - pat_hold) >= 0 ? (unsigned)play : sel_pat) >> 4, first = pg << 4;   /* the page of 16 steps shown */
        { char *t = v->title; strcpy(t, "PATTERN P"); t += 9; t = num(t, (int)ms1_app_pat_slot() + 1, 0, 0); if (pt->steps > 16) { *t++ = ' '; t = num(t, (int)pg + 1, 0, 0); *t++ = '/'; t = num(t, (int)pat_span() >> 4, 0, 0); } if (ms1_app_pat_modified()) { *t++ = ' '; *t++ = '*'; } *t = 0; }   /* "PATTERN P2 2/4 *": slot, page, and not stored yet */
        v->kind = 4; v->sstep = sel_pat >> 4 == pg ? (int)(sel_pat - first) : -1; v->splay = play >= (int)first && play < (int)first + 16 ? play - (int)first : -1;
        for (unsigned j = 0; j < 16; ++j) { const unsigned k = first + j; const int nk = pt->note[k], r = nk - base; v->sv[j] = (int8_t)(k >= pt->steps ? -2 : !nk ? -1 : r < 0 ? 0 : r > 23 ? 23 : r); v->plen[j] = (uint8_t)(nk && k < pt->steps ? ms1_pat_len(pt, k) : 1); v->poff[j] = nk && k < pt->steps ? pt->off[k] : 0; }
        v->k[0].label = "Note";
        if (n) { o = note_name(v->k[0].text, n); *o = 0; v->k[0].v = (float)(n < base ? 0 : n - base > 23 ? 23 : n - base) / 23.f; }
        else strcpy(v->k[0].text, "--");
        v->k[1].label = "Length";   /* length of the note on the cursor step; "--" on a rest */
        if (n) { const unsigned ln = ms1_pat_len(pt, sel_pat & 63); v->k[1].v = (float)(ln - 1U) / 63.f; o = num(v->k[1].text, (int)ln, 0, 0); *o = 0; } else strcpy(v->k[1].text, "--");
        v->k[2].label = "Steps"; v->k[2].v = (float)(pt->steps - 1) / 63.f; o = v->k[2].text; o = num(o, pt->steps, 0, 0); *o = 0;
        v->k[3].label = "Tempo"; v->k[3].v = (float)(pt->tempo - 40) / 200.f; o = v->k[3].text; o = num(o, pt->tempo, 0, 0); *o = 0;
    } else if (page_i == PAGE_SONG) {
        const struct ms1_song *sg = ms1_app_song(); const int pos = ms1_app_song_pos();
        const unsigned first = sel_song / 7U * 7U, cur = sel_song < sg->len ? sel_song : sg->len - 1U;
        { char *t = v->title; strcpy(t, "SONG "); t += 5; t = num(t, (int)cur + 1, 0, 0); *t++ = '/'; t = num(t, sg->len, 0, 0); if (ms1_app_song_modified()) { *t++ = ' '; *t++ = '*'; } *t = 0; }   /* "SONG 3/12 *": entry under the cursor, length, not stored yet */
        v->kind = 6; v->nrows = 7; v->sel = (int)(cur - first); v->splay = pos >= (int)first && pos < (int)first + 7 ? pos - (int)first : -1;
        for (unsigned j = 0; j < 7; ++j) {
            const unsigned k = first + j;
            if (k >= MS1_SONG_MAX) { v->sv[j] = -2; continue; }
            o = v->pv[j]; if (k < 9) *o++ = '0'; o = num(o, (int)k + 1, 0, 0); *o++ = ' '; *o++ = ' '; *o++ = 'P'; o = num(o, sg->slot[k] + 1, 0, 0); *o = 0;
            o = v->rows[j].val; *o++ = 'x'; o = num(o, sg->reps[k], 0, 0); *o = 0;
            v->sv[j] = (int8_t)(k < sg->len ? 0 : -2);
        }
        v->k[0].label = "Slot"; v->k[0].v = (float)sg->slot[cur] / 31.f; o = v->k[0].text; *o++ = 'P'; o = num(o, sg->slot[cur] + 1, 0, 0); *o = 0;
        v->k[1].label = "Repeat"; v->k[1].v = (float)(sg->reps[cur] - 1) / 15.f; o = v->k[1].text; o = num(o, sg->reps[cur], 0, 0); *o = 0;
        v->k[2].label = "Length"; v->k[2].v = (float)(sg->len - 1) / 63.f; o = v->k[2].text; o = num(o, sg->len, 0, 0); *o = 0;
        v->k[3].label = "Play"; v->k[3].is_name = 1; v->k[3].v = sg->on ? 1.f : 0.f; strcpy(v->k[3].text, sg->on ? "Song" : "Pattern");
    } else if (page_i == PAGE_SYSTEM) {
        v->kind = 1;
        put_row(v, "Pattern save", ms1_app_globals()->patAuto ? "Auto" : "Manual", 0); put_row(v, "Song mode", ms1_app_globals()->songLoop ? "Loop" : "Once", 0); strcpy(v->hint, "KNOB 1: save   KNOB 2: song");
        o = b; o = num(o, (int)stat_peak_pct, 0, 0); *o++ = '%'; *o = 0; put_row(v, "Peak DSP load", b, stat_peak_pct > 90 ? COL_RED : 0);
        o = b; o = num(o, (int)stat_over_raw, 0, 0); *o = 0; put_row(v, "Overruns", b, stat_over_raw ? COL_RED : 0);
        o = b; o = num(o, (int)fps_home, 0, 0); memcpy(o, " /s", 4); put_row(v, "HOME screen", b, 0);
        o = b; o = num(o, (int)polls_home, 0, 0); *o++ = '/'; o = num(o, (int)bands_home, 0, 0); memcpy(o, " /s", 4); put_row(v, "Polls/bands", b, 0);   /* control passes and screen bands sent per second on HOME: tells whether drawing, the display link or the pass rate sets the frame rate */   /* frames per second the HOME screen reached the last time it was shown */
        put_row(v, "Firmware", MS1_SHOWN_VERSION, 0);   /* shown version; FM1_RELEASE_VERSION must stay "Vnn" for the SDK build and updater */
    } else if (page_i == PAGE_GLOBAL) {
        const struct ms1_globals *g = ms1_app_globals();
        v->kind = 1;
        if (g->midiCh) { o = b; o = num(o, g->midiCh, 0, 0); *o = 0; put_row(v, "MIDI ch", b, 0); } else put_row(v, "MIDI ch", "OMNI", 0);
        o = b; o = num(o, g->tune, 0, 1); memcpy(o, " ct", 4); put_row(v, "Tune", b, 0);
        o = b; o = num(o, g->transpose, 0, 1); memcpy(o, " st", 4); put_row(v, "Transpose", b, 0);
        strcpy(b, clock_names[g->clock > 2 ? 0 : g->clock]); nice(b); put_row(v, "Clock", b, 0);
        { const float bpm = ms1_app_clock_bpm();
          if (bpm > 0.f) { o = b; o = num(o, (int)(bpm + 0.5f), 0, 0); memcpy(o, " BPM", 5); put_row(v, "MIDI clock", b, ms1_app_clock_active() ? COL_GREEN : 0); } else put_row(v, "MIDI clock", "None", COL_GREY); }
        strcpy(v->hint, "Saved automatically");
    } else if (page_i == PAGE_NAME) {
        v->kind = 3; memcpy(v->edname, p, 12); v->sel = (int)name_pos;
        o = b; o = num(o, (int)name_pos + 1, 0, 0); memcpy(o, " / 12", 6); put_row(v, "Position", b, 0);
        b[0] = p[name_pos] == ' ' ? '_' : (char)p[name_pos]; b[1] = 0; put_row(v, "Character", b, 0);
    } else if (page_i == PAGE_MANAGE) {
        char sn[4]; slot_name(sn, (int)dest_slot);
        v->kind = 1; put_row(v, "Slot", sn, 0);
        strcpy(b, prog_actions[prog_action]); nice(b); put_row(v, "Action", b, 0);
        strcpy(v->hint, "Press SAVE twice to confirm");
    }
    (void)now;
}
/* Signal path pages.  Text slots in v->pv: audio screen 0 OSC1 wave, 1 OSC1 ctrl 1, 2 OSC1 level, 3 OSC2 wave, 4 OSC2 pitch, 5 OSC2 level, 6 noise level, 7 / 8 mixer 1 / 2, 9 filter type, 10 cutoff, 11 resonance, 12 EG
 * intensity, 13 amp level, 14 pan, 15 distortion, 16 mod fx type, 17 depth, 18 delay time, 19 feedback, 20 / 21 EQ high / low gain;  modulation screen 0..2 LFO 1 wave / rate / key sync, 3..5 LFO 2, 6..8 filter EG (A D, S, R),
 * 9..11 amp EG, 12..15 virtual patch sources, 16..19 their destinations.  pen: bit 2 noise off, bit 8 EQ flat (audio); bits 8..11 virtual patch with intensity 0 (modulation). */
static const char *const osc1_short[7] = {"Saw", "Pls", "Tri", "Sin", "Fmt", "Dwg", "Noi"};   /* three letters: the overview boxes are narrow */
static const char *const osc2_short[3] = {"Saw", "Sqr", "Tri"};
static uint8_t last_edit = 3;   /* the edit page shown last (0..12, 13 = a virtual patch page): its block gets the orange frame */
MS1_SZ static void pv_par(struct view *v, unsigned slot, unsigned pg, unsigned i, const uint8_t *p, const uint8_t *t) {   /* the text of parameter i of page pg, as on its own page */
    const struct param *pr = resolve(&pages[pg].p[i], p, t); const int val = param_get(pr, p, t);
    char *o = v->pv[slot];
    if (pr->names) { strncpy(o, pr->names[val], sizeof v->pv[0] - 1); nice(o); } else { o = num(o, val + pr->add, 0, pr->is_signed != 0); *o = 0; }
}
MS1_SZ static void pv_num(struct view *v, unsigned slot, const char *pre, int val, int plus, const char *post) {
    char *o = v->pv[slot]; strcpy(o, pre); o += strlen(pre); o = num(o, val, 0, plus); strcpy(o, post);
}
MS1_SZ static int pv_val(unsigned pg, unsigned i, const uint8_t *p, const uint8_t *t) { return param_get(&pages[pg].p[i], p, t); }
MS1_SZ static void gfx_path(struct view *v, const uint8_t *p, const uint8_t *t) {
    static const uint8_t blk[14] = {0x00, 0x01, 0x03, 0x04, 0xFF, 0x05, 0x12, 0x13, 0x10, 0x11, 0x07, 0x06, 0x08, 0x14};   /* edit page -> (screen << 4) | block */
    const unsigned scr = page_i - PAGE_PATH, code = blk[last_edit];
    v->kind = 5; v->sel = (int)scr; v->phl = code != 0xFFU && (code >> 4) == scr ? (int)(code & 15U) : -1;
    if (!scr) {
        strcpy(v->pv[0], osc1_short[pv_val(0, 0, p, t)]); pv_num(v, 1, "", pv_val(0, 1, p, t), 0, "");   /* wave, then its Ctrl 1 value */
        pv_par(v, 2, 2, 0, p, t);
        strcpy(v->pv[3], osc2_short[pv_val(1, 0, p, t)]);
        { const int semi = pv_val(1, 2, p, t); if (semi) pv_num(v, 4, "", semi, 1, "st"); else pv_num(v, 4, "", pv_val(1, 3, p, t), 1, "ct"); }
        pv_par(v, 5, 2, 1, p, t); pv_par(v, 6, 2, 2, p, t);
        if (!pv_val(2, 2, p, t)) v->pen |= 4U;
        pv_num(v, 7, "1:", pv_val(2, 0, p, t), 0, ""); pv_num(v, 8, "2:", pv_val(2, 1, p, t), 0, "");
        pv_par(v, 9, 3, 3, p, t); pv_par(v, 10, 3, 0, p, t); pv_par(v, 11, 3, 1, p, t); pv_par(v, 12, 3, 2, p, t);
        pv_par(v, 13, 5, 0, p, t);
        { const int pan = pv_val(5, 1, p, t); if (pan) pv_num(v, 14, "", pan, 1, ""); else strcpy(v->pv[14], "C"); }
        pv_par(v, 15, 5, 3, p, t);
        pv_par(v, 16, 11, 0, p, t); pv_par(v, 17, 11, 2, p, t);
        pv_par(v, 18, 10, 2, p, t); pv_par(v, 19, 10, 3, p, t);
        { const int hi = pv_val(12, 1, p, t), lo = pv_val(12, 3, p, t);
          for (unsigned k = 0; k < 2; ++k) {   /* gain in dB, one decimal (the same rounding as the EQ page) */
              const int val = k ? lo : hi, g10 = (val * 120 + (val < 0 ? -31 : 31)) / 63, ag = g10 < 0 ? -g10 : g10; char *o = v->pv[20 + k];
              *o++ = g10 < 0 ? '-' : '+'; o = num(o, ag / 10, 0, 0); *o++ = '.'; o = num(o, ag % 10, 0, 0); *o = 0; }
          if (!hi && !lo) v->pen |= 256U; }
    } else {
        for (unsigned k = 0; k < 2; ++k) { pv_par(v, 3 * k, 8 + k, 0, p, t); pv_par(v, 3 * k + 1, 8 + k, 3, p, t); pv_par(v, 3 * k + 2, 8 + k, 1, p, t); }
        for (unsigned k = 0; k < 2; ++k) {
            char *o = v->pv[6 + 3 * k]; *o++ = 'A'; o = num(o, pv_val(6 + k, 0, p, t), 0, 0); *o++ = ' '; *o++ = 'D'; o = num(o, pv_val(6 + k, 1, p, t), 0, 0); *o = 0;
            pv_num(v, 7 + 3 * k, "S", pv_val(6 + k, 2, p, t), 0, ""); pv_num(v, 8 + 3 * k, "R", pv_val(6 + k, 3, p, t), 0, "");
        }
        for (unsigned k = 0; k < 4; ++k) {
            if (pv_val(PAGE_VPATCH + k, 2, p, t)) { pv_par(v, 12 + k, PAGE_VPATCH + k, 0, p, t); pv_par(v, 16 + k, PAGE_VPATCH + k, 1, p, t); }
            else { strcpy(v->pv[12 + k], "---"); strcpy(v->pv[16 + k], "---"); v->pen |= 1U << (8 + k); }
        }
    }
}
static uint8_t home_view;   /* 0 scope, 1 spectrum */
static const struct hset { const char *lab; uint8_t n; const char *o[4]; } hsets[2][4] = {   /* the four knobs of each HOME view */
    {{"Time", 4, {"5ms", "9ms", "19ms", "37ms"}}, {"Gain", 4, {"Auto", "x2", "x4", "x8"}}, {"Trig", 3, {"Rise", "Fall", "Free"}}, {"Hold", 2, {"Off", "On"}}},
    {{"Range", 3, {"45dB", "60dB", "75dB"}}, {"Slope", 3, {"Flat", "+3dB", "+6dB"}}, {"Fall", 3, {"Fast", "Med", "Slow"}}, {"Peak", 2, {"Off", "On"}}}};
static uint8_t home_set[2][4] = {{2, 0, 0, 0}, {0, 1, 1, 1}};
MS1_SZ static void home_knob(unsigned i, int steps) {
    const struct hset *h = &hsets[home_view][i];
    const int n = (int)home_set[home_view][i] + (steps > 0 ? 1 : -1); home_set[home_view][i] = (uint8_t)(n < 0 ? 0 : n >= h->n ? h->n - 1 : n);
}
MS1_SZ static void home_fill(struct view *v, uint32_t now) {   /* the HOME screen: the scope samples (from a zero crossing, so a steady note stands still) or the spectrum bars, and the knob texts */
    static const int16_t gc[20] = {32734, 32715, 32687, 32642, 32574, 32469, 32306, 32054, 31667, 31072, 30159, 28766, 26654, 23485, 18810, 12098, 2885, -8814, -21618, -31369};   /* 2 cos(2 pi f / 11030) in Q14, for f = 80 Hz .. 5 kHz in 19 equal ratio steps */
    static int16_t last_wave[112], cur[20], pkv[20]; static uint32_t last_t, pk_t[20];
    const uint8_t *st = home_set[home_view]; const int16_t *rb; const unsigned pos = ms1_app_tap_get(&rb);
#define TB(i) rb[(pos + (i)) & 511U]
    for (unsigned i = 0; i < 4; ++i) {
        const struct hset *h = &hsets[home_view][i]; struct knobview *k = &v->k[i];
        k->label = h->lab; k->is_name = 1; strcpy(k->text, h->o[st[i]]); k->v = h->n > 1 ? (float)st[i] / (float)(h->n - 1) : 0.f;
    }
    if (!home_view) {
        if (st[3]) { memcpy(v->wave, last_wave, sizeof last_wave); return; }   /* hold: the picture stays */
        const unsigned t = st[0], dec = t ? 1U << (t - 1U) : 1U, need = t ? 112U * dec : 57U, lim = 512U - need - 1U;
        unsigned s = 0; if (st[2] != 2) for (unsigned i = 1; i < lim; ++i) if (st[2] ? (TB(i - 1) >= 0 && TB(i) < 0) : (TB(i - 1) < 0 && TB(i) >= 0)) { s = i; break; }
        int16_t w[112];
        for (unsigned i = 0; i < 112U; ++i) {
            if (!t) w[i] = (int16_t)((TB(s + i / 2U) + TB(s + (i + 1U) / 2U)) / 2);
            else { int a = 0; for (unsigned j = 0; j < dec; ++j) a += TB(s + dec * i + j); w[i] = (int16_t)(a / (int)dec); }
        }
        int m = st[1] ? 32768 >> st[1] : 1500;
        if (!st[1]) for (unsigned i = 0; i < 112U; ++i) { const int a = w[i] < 0 ? -w[i] : w[i]; if (a > m) m = a; }   /* auto: scaled to the loudest sample, quiet signals are not magnified beyond 1500 of 32768 */
        for (unsigned i = 0; i < 112U; ++i) { const int x = w[i] * 110 / m; last_wave[i] = v->wave[i] = (int8_t)(x > 127 ? 127 : x < -127 ? -127 : x); }
        return;
    }
    /* spectrum: one Goertzel filter per bar over the last 512 samples; the power's log2 (3 dB per step) sets the height */
    static const uint16_t fall_px[3] = {500, 200, 80};   /* px per second */
    const int units = 15 + 5 * (int)st[0], tilt = 5 * (int)st[1]; const uint32_t dt = now - last_t > 200U ? 200U : now - last_t; last_t = now;
    for (unsigned b = 0; b < 20U; ++b) {
        int32_t s1 = 0, s2 = 0; const int32_t c = gc[b];
        for (unsigned n = 0; n < 512U; ++n) { const int32_t s0 = (TB(n) >> 4) + (int32_t)(((int64_t)c * s1) >> 14) - s2; s2 = s1; s1 = s0; }
        uint64_t p = (uint64_t)((int64_t)s1 * s1 + (int64_t)s2 * s2 - (((int64_t)c * s1) >> 14) * s2);
        int lg = -1; while (p) { p >>= 1; ++lg; }                                   /* log2 of the power: 3 dB per step; a full-scale sine is about 38 */
        int h = (lg - (38 - units) + (int)b * tilt / 16) * 60 / units; h = (h < 0 ? 0 : h > 60 ? 60 : h) * 16;   /* 1/16 px */
        if (h >= cur[b]) cur[b] = (int16_t)h; else { const int d = (int)(dt * fall_px[st[2]] * 16U / 1000U); cur[b] = (int16_t)(cur[b] - d > h ? cur[b] - d : h); }
        if (cur[b] >= pkv[b]) { pkv[b] = cur[b]; pk_t[b] = now; } else if ((uint32_t)(now - pk_t[b]) > 700U) { const int d = (int)(dt * 120U * 16U / 1000U); pkv[b] = (int16_t)(pkv[b] - d > cur[b] ? pkv[b] - d : cur[b]); }
        v->wave[b] = (int8_t)(cur[b] >> 4); v->wave[20 + b] = st[3] ? (int8_t)(pkv[b] >> 4) : 0;
    }
#undef TB
}
MS1_SZ static void gfx_build(struct view *v, const uint8_t *p, const uint8_t *t, const char *sn, uint32_t now) {
    memset(v, 0, sizeof *v);
    strcpy(v->slot, sn); strcpy(v->mode, mode_names[(p[16] >> 4) & 3]); memcpy(v->name, p, 12);
    v->timbre[0] = 'T'; v->timbre[1] = (char)('1' + timbre);
    strcpy(v->voice, assign_names[(t[1] >> 6) & 3]);
    { char *o = v->oct; *o++ = 'O'; *o++ = 'C'; *o++ = 'T'; o = num(o, (int)octave_shift - 2, 2, 1); *o = 0; }
    strcpy(v->title, pages[page_i].title); v->tflash = tflash_on;
    { const char *n = ms1_app_notice(now); if (n) { strncpy(v->notice, n, sizeof v->notice - 1); } }
    v->arp_on = (p[32] & 0x80) != 0; v->seq_on = (t[52] & 0x80) != 0; v->pat_on = rec_on ? 2 : ms1_app_running(); v->modified = ms1_app_modified() != 0;
    v->ovr = over_seen_at && (uint32_t)(now - over_seen_at) < 5000U; v->variant = 1;
    { static const uint8_t gof[24] = {7, 8, 6, 1, 14, 10, 2, 2, 3, 3, 5, 9, 4, 11, 15, 17, 0, 0, 0, 0, 0, 0, 13, 16};   /* page -> graph; the virtual patches (25..28) are graph 12 */
      v->graph = page_i < 24 ? gof[page_i] : page_i >= PAGE_VPATCH && page_i < PAGE_VPATCH + 4 ? 12 : 0;
      if (page_i == 3) { v->ftype = t[19] & 3; v->fcut = t[20]; v->fres = t[21]; v->fegi = (int)t[22] - 64; }
      else if (page_i == 8 || page_i == 9) v->gp[2] = (int)page_i - 8;
      else if (page_i == 13) v->ftype = (int)ms1_app_arp_held();   /* ARP 1/2: the held keys shape the pattern */
      else if (page_i == 1) v->ftype = t[7] & 7;
      else if (page_i == PAGE_HOME) { v->graph = 18; v->ftype = home_view; } }   /* OSC 2: the OSC 1 wave rides along for the ring modulation drawing */
    if (page_i <= 12) last_edit = (uint8_t)page_i; else if (page_i >= PAGE_VPATCH && page_i < PAGE_VPATCH + 4) last_edit = 13;
    if (page_i == PAGE_HOME) { home_fill(v, now); strcpy(v->title, home_view ? "SPECTRUM" : "SCOPE"); }
    if (page_i >= PAGE_PATH && page_i < PAGE_HOME) { gfx_path(v, p, t); return; }
    if ((page_i >= PAGE_STEPS && page_i <= PAGE_MANAGE) || page_i == PAGE_PAT || page_i == PAGE_SONG) { gfx_custom(v, p, t, now); return; }
    static const char *const labs[34][4] = {
        [0] = {"Wave", "Ctrl 1", "Ctrl 2", "DWGS"}, [1] = {"Wave", "Mod", "Semitone", "Tune"}, [2] = {"Osc 1", "Osc 2", "Noise", "Porta"},
        [3] = {"Cutoff", "Res", "EG Int", "Type"}, [4] = {"Filt Key", "Filt Vel", "Amp Key", "Amp Vel"}, [5] = {"Level", "Pan", "Gate", "Distort"},
        [6] = {"Attack", "Decay", "Sustain", "Release"}, [7] = {"Attack", "Decay", "Sustain", "Release"},
        [8] = {"Wave", "Key Sync", "BPM", "Freq"}, [9] = {"Wave", "Key Sync", "BPM", "Freq"},
        [10] = {"Type", "Sync", "Time", "Depth"}, [11] = {"Type", "Speed", "Depth", 0}, [12] = {"Hi Freq", "Hi Gain", "Lo Freq", "Lo Gain"},
        [13] = {"Tempo", "Type", "Range", "Gate"}, [14] = {"Resolution", "Swing", "Latch", "Target"}, [15] = {"Resolution", "Last Step", "Type", "Key Sync"}, [16] = {"Loop", "Lane 1", "Lane 2", "Lane 3"},
        [22] = {"Mode", "Voices", "Split At", 0}, [23] = {"Assign", "Trigger", "Priority", "Detune"}, [24] = {"Tune", "Bend", "Transpose", "Vibrato"},
        [25] = {"Source", "Dest", "Intensity", 0}, [26] = {"Source", "Dest", "Intensity", 0}, [27] = {"Source", "Dest", "Intensity", 0}, [28] = {"Source", "Dest", "Intensity", 0} };
    for (unsigned i = 0; i < pages[page_i].n && i < 4; ++i) {
        const struct param *pr = resolve(&pages[page_i].p[i], p, t);
        const int val = param_get(pr, p, t), lo = param_lo(pr);
        struct knobview *k = &v->k[i];
        if (v->graph == 2 || v->graph == 4 || v->graph == 6 || v->graph == 7 || v->graph == 8 || v->graph == 9 || v->graph == 10 || v->graph == 11 || (v->graph >= 13 && v->graph != 18)) v->gp[i] = val;
        else if (v->graph == 5) v->gp[i] = (i == 2 && pr->names) ? val * 127 / 14 : val;   /* delay: type, sync, time (a note value scaled to 0..127 when synced), depth */
        else if (v->graph == 12 && i == 2) v->gp[0] = val;
        else if (v->graph == 3 && i == 0) v->gp[0] = val;
        else if (v->graph == 3 && i == 3) v->gp[1] = pr->names ? val * 127 / 14 : val;
        k->label = labs[page_i][i]; k->v = (float)(val - lo) / (float)(pr->hi - lo); k->bipolar = pr->is_signed != 0;
        if (pr->names) { strncpy(k->text, pr->names[val], sizeof k->text - 1); k->is_name = 1;
            nice(k->text); }   /* SAW -> Saw; names with digits or symbols (24LPF, S&H, 1/4) stay as they are */
        else if (page_i == PAGE_MODE && i == 2) { char *o = note_name(k->text, val); *o = 0; }
        else if (page_i == 12) { char *o = k->text;
            if (!(i & 1)) {   /* band frequency: high 1.0k..18k, low 40 Hz..1.0k */
                const float f = (i == 0 ? 1000.f : 40.f) * ms1_powf(i == 0 ? 18.f : 25.f, (float)val * (1.f / 29.f)); const int fi = (int)(f + 0.5f);
                if (fi >= 1000) { const int d = (fi + 50) / 100; o = num(o, d / 10, 0, 0); *o++ = '.'; o = num(o, d % 10, 0, 0); *o++ = 'k'; } else o = num(o, fi < 100 ? fi : (fi + 5) / 10 * 10, 0, 0);
            } else { const int g10 = (val * 120 + (val < 0 ? -31 : 31)) / 63, ag = g10 < 0 ? -g10 : g10; *o++ = g10 < 0 ? '-' : '+'; o = num(o, ag / 10, 0, 0); *o++ = '.'; o = num(o, ag % 10, 0, 0); *o++ = 'd'; *o++ = 'B'; }
            *o = 0; }
        else { char *o = k->text; o = num(o, val + pr->add, 0, pr->is_signed != 0); *o = 0; }
    }
}
static unsigned paint_last, paint_idle = 1;
MS1_SZ static void rebuild(uint32_t now) {
    paint_idle = 1;   /* only called with no band waiting: the next frame starts at the top */
    const uint8_t *p = ms1_app_program();
    char sn[4];
    slot_name(sn, ms1_app_slot());
    gfx_build(&next_v, p, p + 38 + 108 * timbre, sn, now);
    dirty_rows |= gfx_dirty(&next_v, &shown_v);
    shown_v = next_v;
}
MS1_SZ static void paint(void) {
    if (!dirty_rows || fm1_screen_pending()) return;
    if (paint_idle) { paint_idle = 0; paint_last = ROWS - 1U; }   /* every frame is sent from the top band down; a new frame starts only when the last one is complete, so no band can be starved */
    unsigned r = (paint_last + 1U) % ROWS;
    while (!(dirty_rows & (1U << r))) r = (r + 1U) % ROWS;
    struct gfx g = { band, FM1_SCREEN_WIDTH, (int)(r * CELL_H), CELL_H };
    if (splash_on) scene_splash(&g, splash_ms, MS1_SHOWN_VERSION); else scene_draw(&g, &next_v);
    if (fm1_screen_submit(0, r * CELL_H, FM1_SCREEN_WIDTH, CELL_H, band, FM1_SCREEN_WIDTH * CELL_H) != 0) return;   /* busy or error: retried */
    dirty_rows &= (uint16_t)~(1U << r); paint_last = r; ++bands_cnt; if (!dirty_rows) ++fps_cnt;
}
MS1_SZ static void key_event(unsigned key, int down) {
    if (down) {
        int note = 53 + (int)key + ((int)octave_shift - 2) * 12;
        if (note < 0 || note > 127) return;
        key_note[key] = (uint8_t)note; ms1_app_note((unsigned)note, 100);
    } else if (key_note[key] != 0xFF) { ms1_app_note(key_note[key], 0); key_note[key] = 0xFF; }
    fm1_led_set(14 + key, down);
}
static uint32_t acc_now, acc_last[4];
uint8_t ms1_ctl_exact;   /* bit i: knob i's steps arrive already accelerated (the browser copy replaying a real unit) */
static int eff[4]; static uint8_t eff_set;   /* the steps edit_param really applied this tick, for the controller stream */
MS1_SZ static void edit_param(unsigned i, int steps) {
    if (i >= pages[page_i].n) return;   /* pages with fewer than four parameters (and custom pages) have no knob there */
    const uint8_t *prog = ms1_app_program();
    const struct param *pr = resolve(&pages[page_i].p[i], prog, prog + 38 + 108 * timbre);
    const unsigned base = pr->is_abs ? 0U : 38U + 108U * timbre, off = base + pr->offset;
    int cur = param_get(pr, prog, prog + 38 + 108 * timbre), lo = param_lo(pr), hi = pr->hi;
    /* acceleration: the faster the knob turns (time since its last movement), the bigger each detent; small ranges are capped */
    int mag = 1;
    { const uint32_t dt = (uint32_t)(acc_now - acc_last[i]); acc_last[i] = acc_now;
      const int cap = hi >= 127 ? 8 : (hi >= 32 ? 4 : (hi >= 12 ? 2 : 1));
      mag = dt < 12U ? 8 : dt < 25U ? 5 : dt < 50U ? 3 : dt < 90U ? 2 : 1;
      if (mag > cap) mag = cap;
      if (hi > 127 && mag >= 3) mag *= 2; }   /* wide ranges (tempo 0..300) speed up only when turned fast; slow clicks stay at 1 */
    if (ms1_ctl_exact & (1U << i)) mag = 1;
    eff[i] = steps * mag; eff_set |= (uint8_t)(1U << i);
    int v = cur + steps * mag;
    v = v < lo ? lo : v > hi ? hi : v;
    if (pr->is_signed == 1 && v < -63) v = -63;
    if (v == cur) return;
    if (pr->is_abs == 2) { ms1_app_edit(off, (uint8_t)(v >> 8)); ms1_app_edit(off + 1, (uint8_t)(v & 255)); }
    else if (pr->mask) { uint8_t b = prog[off]; b = (uint8_t)((b & ~(pr->mask << pr->shift)) | ((v & pr->mask) << pr->shift)); ms1_app_edit(off, b); }
    else if (pr->is_signed == 1) ms1_app_edit(off, (uint8_t)(v + 64));
    else ms1_app_edit(off, (uint8_t)v);
}
MS1_SZ static void page_group(unsigned p, unsigned *first, unsigned *count) {   /* the button groups: EDIT 0-5, ENV 6-7, LFO 8-9, FX 10-12, ARP 13-14, SEQ 15-17, GLO 18-19, SAVE 20-21, SEL 22-24, EDIT-hold 25-28 */
    static const uint8_t start[11] = {0, 6, 8, 10, 13, 15, 18, 20, 22, 25, 29};
    if (p == PAGE_HOME) { *first = p; *count = 1; return; }
    if (p >= 31) { *first = 31; *count = 2; return; }
    if (p >= 29) { *first = p; *count = 1; return; }   /* the pattern and the song page: one page each */
    unsigned g = 0; while (g < 9 && p >= start[g + 1]) ++g;
    *first = start[g]; *count = (unsigned)(start[g + 1] - start[g]);
}
static uint8_t group_last[32];   /* the page last shown in each group (indexed by the first page of the group) */
void ms1_ui_get_state(uint8_t o[4]) { o[0] = (uint8_t)page_i; o[1] = (uint8_t)timbre; o[2] = (uint8_t)octave_shift; o[3] = last_edit; }   /* SysEx command 10: where the panel is, so a browser copy can start on the same page */
#ifdef FM1_HOST_TEST
void groove_pages_forget(void) { memset(group_last, 0, sizeof group_last); }
#ifdef FM1_HOST_TEST
void ms1_ui_set_state(unsigned page, unsigned tb, unsigned oct, unsigned last) { if (page < NPAGES) page_i = page; timbre = tb & 1U; if (oct <= 4) octave_shift = oct; if (last <= 13) last_edit = (uint8_t)last; state_dirty = 1; }   /* browser copy only */
#endif
const struct view *groove_view(void) { return &shown_v; }   /* the browser demo runner reads the page title, slot, name and the four knob labels / value texts */
unsigned groove_page_index(void) { return page_i; }
void groove_show_page(unsigned p) { page_i = p; state_dirty = 1; }   /* host tools only (tests/page_shots.c): show a page directly */   /* host tests only: start every button from the first page of its group */
#endif
MS1_SZ static void goto_page(unsigned first, unsigned count) {   /* button: from another group, return to the page you were last on in this group; press again for the next page in it */
    if (page_i >= first && page_i + 1 < first + count) page_i = page_i + 1;
    else if (page_i >= first && page_i < first + count) page_i = first;
    else { const unsigned m = first < 32 ? group_last[first] : 0U; page_i = m >= first && m < first + count ? m : first; }
    state_dirty = 1;
}
void fm1_led_level(unsigned key, unsigned level);   /* app/board/panel.c: 0 off .. 8 full (8 = fm1_led_set(key, 1)) */
void fm1_led_play_green(unsigned level);            /* app/board/panel.c: PLAY/STOP's green LED, 0 .. 8 */
enum { LED_DIM = 1, LED_MID = 4, LED_FULL = 8 };   /* 12.5%, 50%, 100% */
MS1_SZ static unsigned page_button(unsigned p) {   /* the button whose pages these are (index as in the button list below); 14 = none */
    return p <= 5 ? 6U : p <= 7 ? 4U : p <= 9 ? 5U : p <= 12 ? 2U : p <= 14 ? 10U : p <= 17 ? 11U : p <= 19 ? 7U : p <= 21 ? 9U : p <= 24 ? 3U : p <= 28 ? 6U : p == PAGE_PAT || p == PAGE_SONG ? 13U : p == PAGE_HOME ? 8U : 7U;
}
MS1_SZ static void button_leds(uint32_t now, uint32_t held) {   /* idle buttons dim; full for a button that is held, for the button of the page you are on (HOME on the filter page) and for an active function; REC blinks in record mode */
    static uint8_t shown[14];   /* levels are never 0, so the first call writes them all */
    uint8_t lv[14]; memset(lv, LED_DIM, sizeof lv);
    const uint8_t *p = ms1_app_program();
    lv[page_button(page_i)] = LED_FULL;
    for (unsigned k = 0; k < 14; ++k) if ((held >> k) & 1U) lv[k] = LED_FULL;   /* held: lit at once (GLO, SEL and EDIT act on release) */
    if (p[32] & 0x80) lv[10] = LED_FULL;                         /* arpeggiator on */
    if (p[38 + 108 * timbre + 52] & 0x80) lv[11] = LED_FULL;     /* motion sequencer on */
    const unsigned run = ms1_app_running() != 0;
    if (run) lv[12] = 0;                                        /* pattern or song running: PLAY/STOP turns from red to green */
    if (octave_shift != 2) {   /* octave shifted: one octave = half brightness, two octaves = full */
        const unsigned k = octave_shift < 2, o = octave_shift == 1 || octave_shift == 3 ? LED_MID : LED_FULL;
        if (o > lv[1 - k]) lv[1 - k] = o;
    }
    if (rec_on) lv[13] = (now >> 8) & 1U ? LED_FULL : LED_DIM;   /* record mode: blinks about twice a second */
    for (unsigned k = 0; k < 14; ++k) if (lv[k] != shown[k]) { shown[k] = lv[k]; fm1_led_level(k, lv[k]); }
    { static uint8_t green = 255; const uint8_t g = run ? LED_FULL : 0; if (g != green) { green = g; fm1_led_play_green(g); } }
}
extern void ms1_keep_runtime(void);
MS1_SZ void groove_screen_init(void) {
    ms1_keep_runtime();
    memset(key_note, 0xFF, sizeof key_note);
    group_last[0] = 3;   /* EDIT from HOME goes to the filter first */
    fm1_controls_init();
    for (unsigned k = 0; k < 14; ++k) fm1_led_set(k, 1);   /* all button LEDs on at power-up so the panel can be read in the dark */
    for (unsigned k = 14; k < 41; ++k) fm1_led_set(k, 0);
    fm1_screen_init();
    fm1_screen_fill(0, 0, FM1_SCREEN_WIDTH, FM1_SCREEN_HEIGHT, 0);
    dirty_rows = 0x7FFF;   /* full first paint */
    splash_on = 1; splash_t0 = 0; splash_ms = 0;
    ms1_app_init();
    state_dirty = 1; boot_done = 1;
}
MS1_SZ void groove_screen_control(void) {
    if (!boot_done) return;
    struct fm1_controls c;
    fm1_controls_read(&c);
    uint32_t now = fm1_millis();
    if (groove_master_update(c.knob)) state_dirty = 1;
    uint32_t pressed = c.buttons & ~prev_buttons, keys_down = c.keys & ~prev_keys, keys_up = ~c.keys & prev_keys;
    for (unsigned k = 0; k < 27; ++k) {
        if ((keys_down & (1U << k)) && page_i == PAGE_PAT && rec_on) {   /* record mode step entry: the key's note goes into the selected step (and sounds), then the cursor moves on */
            const int pn = 53 + (int)k + ((int)octave_shift - 2) * 12;
            if (pn > 0 && pn < 128) { struct ms1_pat *kp = ms1_app_pat(); if (!kp->note[sel_pat & 63]) { kp->len[sel_pat & 63] = 1; kp->off[sel_pat & 63] = 0; } kp->note[sel_pat & 63] = (uint8_t)pn; last_pat_note = (uint8_t)pn; roll_follow((unsigned)pn); pat_goto((int)sel_pat + 1, now); }
        }
        if (keys_down & (1U << k)) key_event(k, 1);
        if (keys_up & (1U << k)) key_event(k, 0);
    }
    if ((pressed & 0x3FFFU) || keys_down) state_dirty = 1;
    if (page_i == 13) { static unsigned arp_seen; const unsigned hn = ms1_app_arp_held(); if (hn != arp_seen) { arp_seen = hn; state_dirty = 1; } }   /* keys from MIDI or the latch change the ARP graph too */
    /* Buttons (index from ms1_controls.py): 0 OCT-  1 OCT+  2 FX  3 SEL  4 ENV  5 LFO  6 EDIT  7 GLO  8 HOME  9 SAVE  10 ARP  11 SEQ  12 PLAY/STOP  13 REC */
    if (pressed & (1U << 2)) goto_page(10, 3);   /* FX: delay, mod fx, then EQ */
    {   /* SEL: a short press (on release) steps through the program pages (program mode, voice 1 / 2, voice 2 / 2: assign, trigger, priority, unison detune; tune, bend, transpose, vibrato); holding it switches timbre 1/2 */
        static struct hbtn hb; const int r = hbtn_step(&hb, 3, c.buttons, pressed, prev_buttons, now);
        if (r == 1) { timbre ^= 1U; tflash_on = 1; tflash_t = now; state_dirty = 1; }
        else if (r == 2) { goto_page(PAGE_MODE, 3); state_dirty = 1; }
    }
    if (pressed & (1U << 4)) goto_page(6, 2);   /* ENV: filter EG, then amp EG */
    if (pressed & (1U << 5)) goto_page(8, 2);   /* LFO: LFO 1, then LFO 2 */
    {   /* GLO: a short press (on release) opens the global pages (MIDI channel / master tune / transpose, then system info); holding it opens the signal path pages */
        static struct hbtn hb; const int r = hbtn_step(&hb, 7, c.buttons, pressed, prev_buttons, now);
        if (r == 1) goto_page(PAGE_PATH, 2); else if (r == 2) goto_page(PAGE_GLOBAL, 2);
    }
    {   /* EDIT: a short press (on release) steps through the edit pages; holding it opens the virtual patch pages */
        static struct hbtn hb; const int r = hbtn_step(&hb, 6, c.buttons, pressed, prev_buttons, now);
        if (r == 1) { goto_page(PAGE_VPATCH, 4); ms1_app_notify("VIRTUAL PATCHES"); state_dirty = 1; } else if (r == 2) goto_page(0, 6);
    }
   /* EDIT: osc 1, osc 2, mixer/porta, filter, key/velocity, amp */   /* (GLO is reserved for global settings) */
    /* ARP / SEQ: a short press switches the arpeggiator / motion sequencer on or off (on release); holding the button for 0.5 s opens its settings pages
     * (hold again for the second page) and does not switch anything. */
    {
        static struct hbtn hb[2];
        const uint32_t released = ~c.buttons & prev_buttons;
        for (unsigned h = 0; h < 2; ++h) {
            const uint32_t bit = 1U << (10 + h);
            const int r = hbtn_step(&hb[h], 10 + h, c.buttons, pressed, prev_buttons, now);
            if (r == 1) { goto_page(h ? 15 : 13, h ? 3 : 2); ms1_app_notify(h ? "SEQ SETTINGS" : "ARP SETTINGS"); }
            if (released & bit) {
                if (r == 2) {
                    if (h == 0) {
                        const uint8_t a = ms1_app_program()[32];
                        if (a & 0x80) ms1_app_all_off();
                        ms1_app_edit(32, (uint8_t)(a ^ 0x80));
                    } else {
                        const unsigned o = 38U + 108U * timbre + 52U;
                        ms1_app_edit(o, (uint8_t)(ms1_app_program()[o] ^ 0x80));
                    }
                }
                state_dirty = 1;
            }
        }
    }
    if (pressed & (1U << 8)) { if (page_i == PAGE_HOME) home_view ^= 1U; page_i = PAGE_HOME; state_dirty = 1; }   /* HOME: the scope; again: the spectrum */
    {   /* SAVE: a short press (on release) stores the program, asking for a second press; holding it 0.5 s opens the program pages (name, store to / delete / init) */
        static struct hbtn hb; const int r = hbtn_step(&hb, 9, c.buttons, pressed, prev_buttons, now);
        if (r == 1) {
            armed_until = 0;
            dest_slot = ms1_app_slot() < 0 ? 0U : (unsigned)ms1_app_slot();
            goto_page(PAGE_NAME, 2); ms1_app_notify("PROGRAM SETTINGS"); state_dirty = 1;
        }
        if (r == 2) {
            {
                static uint8_t armed_pat;   /* the first press was on the pattern page: SAVE there stores the pattern, not the program */
                const uint8_t pp = page_i == PAGE_PAT || page_i == PAGE_SONG;
                if (armed_until && (int32_t)(armed_until - now) > 0 && armed_pat == pp) {
                    armed_until = 0;
                    if (pp) { ms1_app_pat_save(now); if (page_i == PAGE_SONG) { ms1_app_song_save(now); ms1_app_notify("SONG SAVED"); } else ms1_app_notify("PATTERN SAVED"); }
                    else if (page_i == PAGE_MANAGE) {
                        if (prog_action == 0) (void)ms1_app_store_to(dest_slot);
                        else if (prog_action == 1) (void)ms1_app_delete(dest_slot);
                        else ms1_app_init_edit();
                    } else ms1_app_save();
                } else { armed_until = now + 2000U; armed_pat = pp; ms1_app_notify(pp ? (page_i == PAGE_SONG ? "SAVE SONG?" : "SAVE PATTERN?") : "PRESS SAVE AGAIN"); }
                state_dirty = 1;
            }
        }
    }
    if (page_i == PAGE_NAME && (pressed & 3U)) {   /* name editor: OCT- clears the whole name, OCT+ is a backspace (deletes the character under the cursor and moves back) */
        if (pressed & 1U) { for (unsigned k = 0; k < 12; ++k) ms1_app_edit(k, ' '); name_pos = 0; ms1_app_notify("NAME CLEARED"); }
        else { ms1_app_edit(name_pos, ' '); if (name_pos) --name_pos; }
        state_dirty = 1;
    } else if (page_i == PAGE_PAT && rec_on && (pressed & 3U)) {   /* record mode: OCT- deletes the note on the cursor step and moves to the next; OCT+ adds one (the last pitch used) if the step is empty and moves on. Outside record mode they change the octave */
        struct ms1_pat *dp = ms1_app_pat(); const unsigned i = sel_pat & 63;
        if (pressed & 1U) { dp->note[i] = 0; dp->len[i] = 1; dp->off[i] = 0; pat_goto((int)i + 1, now); }   /* delete and move on to the next step */
        else { if (!dp->note[i]) { dp->note[i] = last_pat_note; dp->len[i] = 1; dp->off[i] = 0; } roll_follow(dp->note[i]); pat_goto((int)i + 1, now); }   /* add (an existing note stays) and move on */
        state_dirty = 1;
    } else
    if ((pressed & (1U << 0)) && octave_shift > 0) { for (unsigned k = 0; k < 27; ++k) key_event(k, 0); --octave_shift; state_dirty = 1; }
    else if ((pressed & (1U << 1)) && octave_shift < 4) { for (unsigned k = 0; k < 27; ++k) key_event(k, 0); ++octave_shift; state_dirty = 1; }
    {   /* REC: a press opens the pattern page (HOME leaves it); on the pattern or song page a short click (on release) switches to the other one; holding it 0.5 s switches record mode on / off (pattern page) */
        static struct hbtn hb; static uint8_t rec_from;
        if (pressed & (1U << 13)) { rec_from = (uint8_t)page_i; if (page_i != PAGE_PAT && page_i != PAGE_SONG) { page_i = PAGE_PAT; state_dirty = 1; } }
        const int r = hbtn_step(&hb, 13, c.buttons, pressed, prev_buttons, now);
        if (r == 1) { if (page_i == PAGE_PAT) { rec_on ^= 1U; ms1_app_notify(rec_on ? "RECORD ON" : "RECORD OFF"); state_dirty = 1; } }
        else if (r == 2 && rec_from == page_i && (page_i == PAGE_PAT || page_i == PAGE_SONG)) { page_i = page_i == PAGE_PAT ? PAGE_SONG : PAGE_PAT; state_dirty = 1; }
    }
    {   /* PLAY/STOP: a short press (on release) starts or stops the pattern; holding it 0.5 s stops all playing notes */
        static struct hbtn hb; const int r = hbtn_step(&hb, 12, c.buttons, pressed, prev_buttons, now);
        if (r == 1) { ms1_app_all_off(); ms1_app_notify("ALL NOTES OFF"); state_dirty = 1; }
        else if (r == 2) { ms1_app_pat_toggle(now); ms1_app_notify(ms1_app_running() ? (ms1_app_song()->on ? "SONG ON" : "PATTERN ON") : (ms1_app_song()->on ? "SONG OFF" : "PATTERN OFF")); state_dirty = 1; }
    }
    /* Encoders: 0 SELECT (program)  6 PRESETS (bank, 16 programs; the step cursor on the step editor and pattern pages)  1 ALGORITHM (page)  2..5 KNOB1..4 (parameters) */
    {
        const int cursor_page = page_i == PAGE_STEPS || page_i == PAGE_PAT || page_i == PAGE_SONG, bank = cursor_page ? 0 : c.encoders[6];
        if (c.encoders[0] && page_i == PAGE_PAT) {   /* SELECT on the pattern page: the pattern slot (P1..P8) being edited, not the program */
            ms1_app_pat_select(slot_step(ms1_app_pat_slot(), c.encoders[0])); sel_pat = 0; pat_hold = 0; roll_follow(ms1_app_pat()->note[0]); state_dirty = 1;
        } else if (c.encoders[0] && page_i == PAGE_SONG) {   /* SELECT on the song page: the pattern slot of the entry under the cursor */
            struct ms1_song *sg = ms1_app_song(); const unsigned k = sel_song < sg->len ? sel_song : sg->len - 1U;
            sg->slot[k] = (uint8_t)slot_step(sg->slot[k], c.encoders[0]); state_dirty = 1;
        } else if (c.encoders[0] || bank) {
            int s = ms1_app_slot() < 0 ? 0 : ms1_app_slot();
            s = (s + c.encoders[0] + 16 * bank) & 127;
            ms1_app_select((unsigned)s); state_dirty = 1;
        }
        if (cursor_page && c.encoders[6]) {
            if (page_i == PAGE_STEPS) sel_step = (unsigned)((int)sel_step + c.encoders[6]) & 15U;
            else if (page_i == PAGE_SONG) { const int n = (int)ms1_app_song()->len; sel_song = (unsigned)((((int)sel_song + c.encoders[6]) % n + n) % n); }
            else pat_goto((int)sel_pat + c.encoders[6], now);
            state_dirty = 1;
        }
    }
    if (c.encoders[1] && page_i == PAGE_PAT) {   /* ALGORITHM on the pattern page (a group of one page): nudges the note on the cursor step, 1/8 step per click, up to half a step early / late */
        struct ms1_pat *pt = ms1_app_pat(); int8_t *o = &pt->off[sel_pat & 63];
        if (pt->note[sel_pat & 63]) { const int n = *o + c.encoders[1]; *o = (int8_t)(n < -4 ? -4 : n > 4 ? 4 : n); pat_hold = now + 3000U; state_dirty = 1; }
    } else if (c.encoders[1] && page_i == PAGE_HOME) { home_view ^= 1U; state_dirty = 1;   /* ALGORITHM on HOME: the other view */
    } else if (c.encoders[1]) {   /* ALGORITHM: steps through the pages of the current group only (EDIT, ENV, LFO, FX, ARP, SEQ, GLO, SAVE, VOICE) */
        unsigned first, count; page_group(page_i, &first, &count);
        int pg = (int)(page_i - first) + (c.encoders[1] > 0 ? 1 : -1);
        page_i = first + (unsigned)((pg + (int)count) % (int)count); state_dirty = 1;
    }
    { unsigned gf, gc; page_group(page_i, &gf, &gc); if (gf < 32) group_last[gf] = (uint8_t)page_i; }   /* remembered for the next press of that group's button */
    if (page_i == PAGE_STEPS) {
        const unsigned qo = 38U + 108U * timbre + 54U + 18U * sel_lane;
        const uint8_t *q = ms1_app_program() + qo;
        if (c.encoders[2]) {   /* KNOB1: value of the selected step */
            int v = (int)(q[2 + sel_step] & 127) - 64 + c.encoders[2] * (c.encoders[2] < -2 || c.encoders[2] > 2 ? 3 : 1);
            v = v < -63 ? -63 : v > 63 ? 63 : v; ms1_app_edit(qo + 2 + sel_step, (uint8_t)(v + 64)); state_dirty = 1;
        }
        if (c.encoders[3]) { int l = (int)sel_lane + (c.encoders[3] > 0 ? 1 : -1); sel_lane = (unsigned)(l < 0 ? 2 : l > 2 ? 0 : l); state_dirty = 1; }   /* KNOB2: lane */
        if (c.encoders[4]) { ms1_app_edit(qo + 1, (uint8_t)(q[1] ^ 1U)); state_dirty = 1; }   /* KNOB3: smooth on/off */
        if (c.encoders[5]) { int k = (int)(q[0] > 30 ? 0 : q[0]) + c.encoders[5]; k = k < 0 ? 0 : k > 30 ? 30 : k; ms1_app_edit(qo, (uint8_t)k); state_dirty = 1; }   /* KNOB4: target knob */
    } else if (page_i == PAGE_GLOBAL) {
        struct ms1_globals g = *ms1_app_globals(); int ch = 0;
        if (c.encoders[2]) { int v = (int)g.midiCh + (c.encoders[2] > 0 ? 1 : -1); g.midiCh = (uint8_t)(v < 0 ? 0 : v > 16 ? 16 : v); ch = 1; }
        if (c.encoders[3]) { int v = g.tune + c.encoders[3]; g.tune = (int8_t)(v < -50 ? -50 : v > 50 ? 50 : v); ch = 1; }
        if (c.encoders[4]) { int v = g.transpose + (c.encoders[4] > 0 ? 1 : -1); g.transpose = (int8_t)(v < -12 ? -12 : v > 12 ? 12 : v); ch = 1; }
        if (c.encoders[5]) { int v = g.clock + (c.encoders[5] > 0 ? 1 : -1); g.clock = (int8_t)(v < 0 ? 0 : v > 2 ? 2 : v); ch = 1; }
        if (ch) { ms1_app_set_globals(&g); state_dirty = 1; }
    } else if (page_i == PAGE_SYSTEM) {
        if (c.encoders[2]) { struct ms1_globals g = *ms1_app_globals(); const uint8_t a = c.encoders[2] > 0; if (a != g.patAuto) { g.patAuto = a; ms1_app_set_globals(&g); state_dirty = 1; } }   /* KNOB 1: pattern auto-save */
        if (c.encoders[3]) { struct ms1_globals g = *ms1_app_globals(); const uint8_t a = c.encoders[3] > 0; if (a != g.songLoop) { g.songLoop = a; ms1_app_set_globals(&g); state_dirty = 1; } }   /* KNOB 2: song loops / plays once */
    } else if (page_i == PAGE_NAME) {
        if (c.encoders[2]) { int v = (int)name_pos + (c.encoders[2] > 0 ? 1 : -1); name_pos = (unsigned)(v < 0 ? 11 : v > 11 ? 0 : v); state_dirty = 1; }
        if (c.encoders[4]) { name_pos = c.encoders[4] > 0 ? 11U : 0U; state_dirty = 1; }   /* KNOB 3: jump to the last / first character */
        if (c.encoders[3]) {
            const int nc = (int)sizeof name_chars - 1; int ci = 0;
            char cur = (char)ms1_app_program()[name_pos]; if (cur >= 'a' && cur <= 'z') cur = (char)(cur - 32);
            for (int k = 0; k < nc; ++k) if (name_chars[k] == cur) ci = k;
            ci = (ci + (c.encoders[3] > 0 ? 1 : -1) + nc) % nc;
            ms1_app_edit(name_pos, (uint8_t)name_chars[ci]); state_dirty = 1;
        }
    } else if (page_i == PAGE_MANAGE) {
        if (c.encoders[2]) { dest_slot = (dest_slot + 128U + (unsigned)(c.encoders[2] > 0 ? 1 : -1)) & 127U; armed_until = 0; state_dirty = 1; }
        if (c.encoders[3]) { int v = (int)prog_action + (c.encoders[3] > 0 ? 1 : -1); prog_action = (unsigned)(v < 0 ? 2 : v > 2 ? 0 : v); armed_until = 0; state_dirty = 1; }
    } else if (page_i == PAGE_SONG) {
        struct ms1_song *sg = ms1_app_song(); if (sel_song >= sg->len) sel_song = sg->len - 1U;
        if (c.encoders[2]) { sg->slot[sel_song] = (uint8_t)slot_step(sg->slot[sel_song], c.encoders[2]); state_dirty = 1; }   /* KNOB1: pattern slot of the entry */
        if (c.encoders[3]) { const int r = sg->reps[sel_song] + (c.encoders[3] > 0 ? 1 : -1); sg->reps[sel_song] = (uint8_t)(r < 1 ? 1 : r > 16 ? 16 : r); state_dirty = 1; }   /* KNOB2: repeats */
        if (c.encoders[4]) {   /* KNOB3: length of the song; new entries copy the last one */
            const int n = (int)sg->len + c.encoders[4], nl = n < 1 ? 1 : n > MS1_SONG_MAX ? MS1_SONG_MAX : n;
            for (int k = sg->len; k < nl; ++k) { sg->slot[k] = sg->slot[sg->len - 1]; sg->reps[k] = 1; }
            sg->len = (uint8_t)nl; if (sel_song >= sg->len) sel_song = sg->len - 1U; state_dirty = 1;
        }
        if (c.encoders[5]) { sg->on = c.encoders[5] > 0; state_dirty = 1; }   /* KNOB4: PLAY/STOP plays the song or the pattern */
    } else if (page_i == PAGE_PAT) {
        struct ms1_pat *pt = ms1_app_pat();
        if (c.encoders[2] || c.encoders[3] || c.encoders[4]) pat_hold = now + 3000U;
        if (c.encoders[2]) {   /* KNOB1: note of the selected step (down past the lowest note = rest); the roll scrolls to follow it */
            uint8_t *nn = &pt->note[sel_pat & 63]; int n = *nn;
            if (!n) n = c.encoders[2] > 0 ? (int)roll_base + 12 + c.encoders[2] - 1 : 0; else n += c.encoders[2];
            if (!*nn) { pt->len[sel_pat & 63] = 1; pt->off[sel_pat & 63] = 0; }   /* a new note starts one step long, on the grid */
            *nn = (uint8_t)(n < 36 ? 0 : n > 108 ? 108 : n); if (*nn) last_pat_note = *nn; else { pt->len[sel_pat & 63] = 1; pt->off[sel_pat & 63] = 0; } roll_follow(*nn); state_dirty = 1;
        }
        if (c.encoders[3] && pt->note[sel_pat & 63]) {   /* KNOB2: length of the note on the cursor step (nothing on a rest); it may run past the next note (they overlap), up to one pass of the pattern */
            const unsigned i = sel_pat & 63, cur = ms1_pat_len(pt, i), mx = pt->steps; int l = (int)cur + c.encoders[3];
            pt->len[i] = (uint8_t)(l < 1 ? 1 : (unsigned)l > mx ? mx : l); state_dirty = 1;
        }
        if (c.encoders[4]) { int n = pt->steps + c.encoders[4]; pt->steps = (uint8_t)(n < 1 ? 1 : n > MS1_PAT_MAX ? MS1_PAT_MAX : n); if (pt->next >= pt->steps) pt->next = 0; if (sel_pat >= pat_span()) sel_pat = pat_span() - 1U; state_dirty = 1; }   /* KNOB3: pattern length */
        if (c.encoders[5]) { int t = pt->tempo + c.encoders[5] * (c.encoders[5] < -2 || c.encoders[5] > 2 ? 3 : 1); pt->tempo = (uint16_t)(t < 40 ? 40 : t > 240 ? 240 : t); state_dirty = 1; }   /* KNOB4: tempo */
    } else if (page_i == PAGE_HOME) {
        for (unsigned i = 0; i < 4; ++i) if (c.encoders[2 + i]) { home_knob(i, c.encoders[2 + i]); state_dirty = 1; }
    } else
    for (unsigned i = 0; i < 4; ++i) if (c.encoders[2 + i]) {
        acc_now = now; edit_param(i, c.encoders[2 + i]); state_dirty = 1;
    }
    if (page_i == PAGE_STEPS) { const int ph = ms1_app_seq_step(timbre); if (ph != led_play_prev) { led_play_prev = ph; state_dirty = 1; } }   /* the playing step is shown on the screen: redraw when it moves */
    if (rec_on && page_i != PAGE_PAT) { rec_on = 0; state_dirty = 1; }   /* record mode ends when the pattern page is left */
    {   /* the playing step moves on its own: redraw when it changes (on the pattern page) or when the pattern starts / stops (PAT in the bottom bar) */
        static int pl_prev = -9, sp_prev = -9; static uint8_t run_prev;
        const int run = ms1_app_running(), pl = ms1_app_play_step(), sp = ms1_app_song_pos();
        if (run != run_prev || (page_i == PAGE_PAT && pl != pl_prev) || (page_i == PAGE_SONG && sp != sp_prev)) state_dirty = 1;
        run_prev = (uint8_t)run; pl_prev = pl; sp_prev = sp;
    }
    if (ms1_ctl_stream) {   /* controller stream: the whole button / key state plus the encoder steps not yet reported (7 bit each, 64 = no movement); a message that could not be sent is repeated on the next tick */
        static int pend[7]; static uint32_t sb, sk; static uint8_t first = 1, seq;
        int moved = first || c.buttons != sb || c.keys != sk;
        for (unsigned i = 0; i < 7; ++i) { pend[i] += (i >= 2 && i < 6 && (eff_set >> (i - 2) & 1U)) ? eff[i - 2] : c.encoders[i]; if (pend[i]) moved = 1; }   /* parameter knobs: the accelerated steps, so the copy lands on the same value */
        if (moved) {
            uint8_t m[23] = {0xF0, 0x7D, 'M', 'S', '1', 0x60, (uint8_t)(c.buttons & 127U), (uint8_t)((c.buttons >> 7) & 127U), (uint8_t)(c.keys & 127U), (uint8_t)((c.keys >> 7) & 127U), (uint8_t)((c.keys >> 14) & 127U), (uint8_t)((c.keys >> 21) & 127U)};
            int d[7];
            for (unsigned i = 0; i < 7; ++i) { d[i] = pend[i] > 63 ? 63 : pend[i] < -63 ? -63 : pend[i]; m[12 + i] = (uint8_t)(64 + d[i]); }
            { const int sl = ms1_app_slot(); m[19] = (uint8_t)(sl < 0 ? 0 : sl & 127); m[20] = (uint8_t)((sl >= 0 ? 1U : 0U) | (ms1_app_modified() ? 2U : 0U)); }   /* the program slot the unit is on, and whether it has unsaved edits */
            m[21] = seq; m[22] = 0xF7;   /* running number: the receiver ignores a message it has already seen (the same number twice in a row) */
            if (fm1_midi_send_port(FM1_MIDI_USB, m, sizeof m) == 0) { seq = (uint8_t)((seq + 1U) & 127U); sb = c.buttons; sk = c.keys; first = 0; for (unsigned i = 0; i < 7; ++i) pend[i] -= d[i]; }
        }
    }
    eff_set = 0;
    prev_buttons = c.buttons; prev_keys = c.keys;
    ms1_app_poll(now);
    {   /* the keys of the pattern notes that are sounding light as if they were pressed (notes outside the 27 keys have none); a key held by hand stays lit */
        const struct ms1_pat *lps[2] = {ms1_app_pat(), ms1_app_player()}; uint32_t lit = 0;
        for (unsigned q = 0; q < 2; ++q) for (unsigned s = 0; s < MS1_PAT_POLY; ++s) if (lps[q]->snd[s].n) { const int pk = (int)lps[q]->snd[s].n - 53 - ((int)octave_shift - 2) * 12; if (pk >= 0 && pk < 27) lit |= 1U << pk; }
        for (unsigned k = 0; k < 27; ++k) {
            if (((pat_led & ~lit & ~c.keys) >> k) & 1U) fm1_led_set(14 + k, 0);
            if ((lit >> k) & 1U) fm1_led_set(14 + k, 1);   /* asserted every cycle: OCT-/OCT+ and key releases clear the key LEDs */
        }
        pat_led = lit;
    }
    if (!splash_on) button_leds(now, c.buttons);   /* all buttons stay at full brightness during the splash */
    if (now - last_stats >= 250U) {
        struct fm1_audio_stats st; fm1_audio_stats_read(&st);
        uint32_t clk = fm1_device_clock(), block = clk ? (uint32_t)((uint64_t)clk * FM1_BLOCK_FRAMES / 44118U) : 0;
        stat_peak_pct = block ? (unsigned)((uint64_t)st.peak_ticks * 100U / block) : 0;
        stat_over = st.overruns > 9 ? 9 : st.overruns;
        if (st.overruns > stat_over_raw) over_seen_at = now ? now : 1U;
        stat_over_raw = st.overruns > 99999 ? 99999 : st.overruns;
        last_stats = now; state_dirty = 1;
    }
    if (armed_until && (int32_t)(armed_until - now) <= 0) { armed_until = 0; state_dirty = 1; }
    { static uint32_t fps_t; ms1_app_tap_enable(page_i == PAGE_HOME);
      if ((uint32_t)(now - fps_t) >= 1000U) { if (page_i == PAGE_HOME) { fps_home = fps_cnt; polls_home = polls_cnt; bands_home = bands_cnt; } fps_cnt = 0; polls_cnt = 0; bands_cnt = 0; fps_t = now; }
      ++polls_cnt;
      if (page_i == PAGE_HOME) state_dirty = 1; }   /* HOME: the scope / spectrum are rebuilt every control pass (a frame is only started when the last one is complete, and only the bands that changed are sent) */
    if (tflash_on && (int32_t)(now - tflash_t - 2000U) >= 0) { tflash_on = 0; state_dirty = 1; }
    const char *shown_notice = ms1_app_notice(now);
    if (shown_notice != last_notice) { last_notice = shown_notice; state_dirty = 1; }
    if (splash_on) {
        if (!splash_t0) splash_t0 = now ? now : 1U;
        if (!dirty_rows) {   paint_idle = 1;   /* one splash frame per full repaint: all bands are drawn from the same time */
            splash_ms = now - splash_t0;
            if (splash_ms >= MS1_SPLASH_MS || ((pressed & 0x3FFFU) || keys_down)) { splash_on = 0; rebuild(now); dirty_rows = 0x7FFF; state_dirty = 0; }
            else dirty_rows = (splash_ms >= 250U && splash_ms < 700U) || splash_ms > MS1_SPLASH_MS - 170U ? 0x7FFFU : (splash_ms < 1050U ? 0x07F8U : 0U);   /* bands 3..10 hold the wave; the text bands only change while it fades; nothing is redrawn while the finished picture stays */
        }
    }
    else if (state_dirty && !dirty_rows) { state_dirty = 0; rebuild(now); }   /* a frame is painted from one state: changes that arrive while it is being sent wait for the next frame, so the graph is never torn between two values */
    paint();
}

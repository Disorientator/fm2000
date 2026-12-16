/* Page screenshots for the help page (release/page-map.png): runs the app against a fake FM-1 SDK and captures every page. See the usage lines above main(). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "fm1.h"
#include "board/fm1_ledpwm.h"
#include "ms1_app.h"
#include "ms1_synth.h"
#include "ms1_store.h"
#include "ms1_pat.h"

/* ---- fake SDK ---- */
static uint8_t flash[536576]; static uint32_t now_ms; static int flash_erases, flash_writes;
uint32_t fm1_millis(void) { return now_ms; }
uint32_t fm1_flash_size(void) { return sizeof flash; }
int fm1_flash_read(uint32_t o, void *d, size_t n) { if (o + n > sizeof flash) return -1; memcpy(d, flash + o, n); return 0; }
int fm1_flash_erase(uint32_t o) { if (o % 4096) return -1; memset(flash + o, 0xFF, 4096); ++flash_erases; return 0; }
int fm1_flash_write(uint32_t o, const void *d, size_t n) { for (size_t i = 0; i < n; ++i) { if ((flash[o + i] & ((const uint8_t *)d)[i]) != ((const uint8_t *)d)[i]) return -4; flash[o + i] &= ((const uint8_t *)d)[i]; } ++flash_writes; return 0; }
static uint8_t last_reply[8]; static int replies; static uint8_t last_big[16]; static size_t last_n;
unsigned fm1_midi_input_source(void) { return FM1_MIDI_USB; }
void fm1_control_request(void) {}
int fm1_midi_send_port(unsigned p, const uint8_t *m, size_t n) { (void)p; if (n <= 16) { memcpy(last_big, m, n); last_n = n; } if (n == 8) { memcpy(last_reply, m, 8); ++replies; } return 0; }
static struct fm1_controls ctl; static uint64_t leds;   /* 41 LEDs: 14 buttons, 27 keys */
#define KEYLEDS ((uint32_t)((leds >> 14) & 0x7FFFFFF))
void fm1_controls_init(void) {} void fm1_controls_read(struct fm1_controls *s) { *s = ctl; memset(ctl.encoders, 0, sizeof ctl.encoders); }
static uint8_t lvl[41], play_green; void fm1_led_play_green(unsigned l) { play_green = (uint8_t)l; } void fm1_led_level(unsigned k, unsigned l) { lvl[k % 41] = (uint8_t)l; }   /* button brightness 0..8 */
void fm1_led_set(unsigned k, int on) { if (k < 14) lvl[k] = on ? 8 : 0; if (on) leds |= 1ull << (k & 63); else leds &= ~(1ull << (k & 63)); }
void fm1_screen_init(void) {} void fm1_screen_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
static int submits; static uint16_t screen[240][240];
static int sublog[4096], nsub;
int fm1_screen_submit(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *px, size_t n) { (void)n; if (nsub < 4096) sublog[nsub++] = (int)(y / 16); for (unsigned r = 0; r < h; ++r) memcpy(&screen[y + r][x], px + r * w, w * 2); ++submits; return 0; }
int fm1_screen_pending(void) { return 0; }
uint32_t fm1_device_clock(void) { return 24000000u; }
void fm1_audio_stats_read(struct fm1_audio_stats *s) { memset(s, 0, sizeof *s); s->peak_ticks = 27000; }
int groove_master_update(unsigned adc) { (void)adc; return 0; }
void groove_screen_init(void); void groove_screen_control(void);

static int fails;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
static double render_rms(int blocks) {
    static int32_t out[FM1_BLOCK_WORDS]; double s = 0; long n = 0;
    for (int b = 0; b < blocks; ++b) { ms1_app_render(out); for (int i = 0; i < FM1_BLOCK_WORDS; ++i) { double v = out[i] / 8388608.0; s += v * v; ++n; } }
    return sqrt(s / (double)n);
}
static void tick(int n) { while (n--) { now_ms += 2; groove_screen_control(); render_rms(1); } }
static void send_note(int on, int note) { uint8_t m[3] = {(uint8_t)(on ? 0x90 : 0x80), (uint8_t)note, (uint8_t)(on ? 100 : 0)}; fm1_app_midi_received(FM1_MIDI_USB, m, 3); }
static size_t read_file(const char *p, uint8_t *b, size_t cap) { FILE *f = fopen(p, "rb"); if (!f) return 0; size_t n = fread(b, 1, cap, f); fclose(f); return n; }
static void pack7(const uint8_t *in, int n, uint8_t *out, int *olen) {
    int o = 0; for (int i = 0; i < n; i += 7) { int m = 0, k = (n - i < 7 ? n - i : 7); out[o] = 0; for (int j = 0; j < k; ++j) { if (in[i + j] & 0x80) m |= 1 << j; out[o + 1 + j] = in[i + j] & 0x7F; } out[o] = (uint8_t)m; o += 1 + k; } *olen = o; }

void groove_show_page(unsigned p);
static uint8_t sprite[1440 * 1440 * 3];   /* the screens, 6 per row, in page order, */
static void put_sprite(unsigned page) { for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { const uint16_t p = screen[y][x]; uint8_t *o = sprite + (((page / 6) * 240 + y) * 1440 + (page % 6) * 240 + x) * 3;
    o[0] = (uint8_t)(((p >> 11) & 31) * 255 / 31); o[1] = (uint8_t)(((p >> 5) & 63) * 255 / 63); o[2] = (uint8_t)((p & 31) * 255 / 31); } }
/* Page screenshots for the page map download (release/page-map.png).  Host tool, not part of the test run:
 *   gcc -O1 -w -DFM1_HOST_TEST -I sdk/include -I app/ms1 -I app tests/page_shots.c app/midi_router.c <app/ms1/*.c without ms1_keep.c> <a stub for ms1_keep_runtime> -lm -o page_shots
 *   THEME=1 ./page_shots ...   (the accent colour 0..5 for the sprite sheet: cyan, amber, green, magenta, ice, red)
 *   ./page_shots release/FM2000-Presets.syx 1 pagemap.ppm      (program 2 of the bank, staged with a delay, mod FX, arpeggiator, pattern and song)
 * then: python3 tests/make_pagemap.py pagemap.ppm release/page-map.png.  The firmware's own renderer draws every screen. */
int main(int argc, char **argv) {
    memset(flash, 0xFF, sizeof flash);
    groove_screen_init(); tick(5); render_rms(250); tick(4000);
    static uint8_t syx[40000]; size_t n = read_file(argv[1], syx, sizeof syx); int idx = atoi(argv[2]);
    uint8_t prog[254]; if (!ms1_bank_extract(syx, n, idx, prog)) { puts("extract failed"); return 1; }
    prog[22] = 1; prog[19] &= 0x7F; prog[20] = 70; prog[21] = 80;              /* delay: cross, time 70, depth 80 */
    prog[25] = 1; prog[23] = 40; prog[24] = 80;                                /* mod fx: ensemble */
    prog[26] = 20; prog[27] = 64 + 12; prog[28] = 8; prog[29] = 64 - 6;        /* EQ */
    prog[32] = 0x80; prog[30] = 0; prog[31] = 120; prog[33] = 0x20; prog[34] = 70; prog[35] = 1; prog[36] = 20;   /* arp on, 120, up, 3 oct */
    prog[38+24] = 64 + 30; prog[38+23] = 64 + 20; prog[38+29] = 64 + 10; prog[38+28] = 64 + 40;   /* key / velocity */
    prog[38+46] = 0x42; prog[38+47] = 64 + 30; prog[38+48] = 0x54; prog[38+49] = 64 + 20; prog[38+50] = 0x45; prog[38+51] = 64 + 25;   /* virtual patches 2-4 */
    uint8_t frame[400]; int len; frame[0] = 0xF0; frame[1] = 0x42; frame[2] = 0x30; frame[3] = 0x58; frame[4] = 0x40;
    pack7(prog, 254, frame + 5, &len); frame[5 + len] = 0xF7; fm1_app_sysex(frame, (size_t)(6 + len)); tick(50);
    { uint8_t st[8] = {0xF0, 0x7D, 'M', 'S', '1', 1, 0, 0xF7}; fm1_app_sysex(st, 8); tick(400); uint8_t pc[2] = {0xC0, 0}; fm1_app_midi_received(FM1_MIDI_USB, pc, 2); tick(2500); }
    if (getenv("THEME")) { struct ms1_globals gg = *ms1_app_globals(); gg.theme = (uint8_t)atoi(getenv("THEME")); ms1_app_set_globals(&gg); tick(50); }
    struct ms1_pat *pt = ms1_app_pat(); pt->steps = 16; { static const uint8_t nt[16] = {60, 0, 63, 65, 0, 67, 65, 0, 60, 62, 0, 63, 0, 67, 70, 0}; for (int i = 0; i < 16; ++i) { pt->note[i] = nt[i]; pt->len[i] = 1; pt->off[i] = 0; } }
    struct ms1_song *sg = ms1_app_song(); sg->len = 4; sg->slot[0] = 0; sg->reps[0] = 2; sg->slot[1] = 1; sg->reps[1] = 1; sg->slot[2] = 0; sg->reps[2] = 4; sg->slot[3] = 2; sg->reps[3] = 1; sg->on = 1;
    tick(40);
    for (unsigned p = 0; p <= 32; ++p) {
        if (p == 13) { send_note(1, 60); send_note(1, 64); send_note(1, 67); }
        groove_show_page(p); tick(60); put_sprite(p);
        if (p == 13) { send_note(0, 60); send_note(0, 64); send_note(0, 67); tick(10); }
    }
    send_note(1, 48); send_note(1, 55); send_note(1, 60);   /* HOME: the scope, with a chord held */
    groove_show_page(33); ctl.buttons = 0; tick(120); put_sprite(33);
    send_note(0, 48); send_note(0, 55); send_note(0, 60);
    FILE *of = fopen(argv[3], "wb"); fprintf(of, "P6\n1440 1440\n255\n"); fwrite(sprite, 1, sizeof sprite, of); fclose(of); puts("done"); return 0; }

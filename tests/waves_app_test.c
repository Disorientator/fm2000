/* DWGS user waves, application layer: SysEx upload, flash records, restart, clear, verify.  Build like host_app_test.c (see tests/ docs):
 *   gcc -O1 -w -DFM1_HOST_TEST -I sdk/include -I app/ms1 -I app tests/waves_app_test.c app/midi_router.c $(ls app/ms1/*.c | grep -v ms1_keep) keepstub.c -lm
 *   add -DFLASH_BYTES=45056 for a flash with room for no waves. */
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
#ifndef FLASH_BYTES
#define FLASH_BYTES 536576
#endif
static uint8_t flash[FLASH_BYTES]; static uint32_t now_ms; static int flash_erases, flash_writes;
uint32_t fm1_millis(void) { return now_ms; }
uint32_t fm1_flash_size(void) { return sizeof flash; }
int fm1_flash_read(uint32_t o, void *d, size_t n) { if (o + n > sizeof flash) return -1; memcpy(d, flash + o, n); return 0; }
int fm1_flash_erase(uint32_t o) { if (o % 4096) return -1; memset(flash + o, 0xFF, 4096); ++flash_erases; return 0; }
int fm1_flash_write(uint32_t o, const void *d, size_t n) { for (size_t i = 0; i < n; ++i) { if ((flash[o + i] & ((const uint8_t *)d)[i]) != ((const uint8_t *)d)[i]) return -4; flash[o + i] &= ((const uint8_t *)d)[i]; } ++flash_writes; return 0; }
static uint8_t last_reply[8]; static int replies; static uint8_t last_big[32]; static int fails_big; static uint8_t big_msg[256]; static size_t big_n; static uint8_t cap[96][20]; static unsigned capn, cap_on; static size_t last_n;
unsigned fm1_midi_input_source(void) { return FM1_MIDI_USB; }
void fm1_control_request(void) {}
int fm1_midi_send_port(unsigned p, const uint8_t *m, size_t n) { (void)p; if (n > 128) { fails_big++; } if (n > 32 && n <= sizeof big_msg) { memcpy(big_msg, m, n); big_n = n; } if (n <= 32) { memcpy(last_big, m, n); last_n = n; if (cap_on && capn < 96 && n <= 20) { memcpy(cap[capn], m, n); ++capn; } } if (n == 8) { memcpy(last_reply, m, 8); ++replies; } return 0; }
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
void fm1_audio_stats_read(struct fm1_audio_stats *s) { memset(s, 0, sizeof *s); s->peak_ticks = 800000; }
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


void groove_pages_forget(void);
#ifndef FLASH_BYTES_X
#endif
static uint8_t payload(unsigned n, uint8_t *pl) { memset(pl, 0, MS1_WAVE_PAYLOAD); pl[0] = (uint8_t)(int8_t)(n % 7 - 3); pl[1] = (uint8_t)(10 + n % 50);
    for (int k = 1; k <= pl[1]; ++k) { pl[1 + k] = (uint8_t)(255 - ((k * 7 + n) % 200)); pl[1 + MS1_WAVE_MAXH + k] = (uint8_t)((k * 37 + n * 11) & 255); } return pl[1]; }
static uint32_t sum_of(const uint8_t *p) { uint32_t s = 0; for (unsigned i = 0; i < MS1_WAVE_PAYLOAD; ++i) s += (uint32_t)p[i] * (i + 1u); return (s & 0x1FFFFFu) | 0x200000u; }
static void put_wave(unsigned n, const uint8_t *pl) { uint8_t fr[260]; int ol; fr[0] = 0xF0; fr[1] = 0x7D; fr[2] = 'M'; fr[3] = 'S'; fr[4] = '1'; fr[5] = 0x20; fr[6] = (uint8_t)n; pack7(pl, MS1_WAVE_PAYLOAD, fr + 7, &ol); fr[7 + ol] = 0xF7; last_n = 0; fm1_app_sysex(fr, (size_t)(8 + ol)); tick(3); }
static void cmd(unsigned c, unsigned a) { uint8_t q[8] = {0xF0, 0x7D, 'M', 'S', '1', (uint8_t)c, (uint8_t)a, 0xF7}; last_n = 0; fm1_app_sysex(q, 8); tick(3); }
int main(void) {
    memset(flash, 0xFF, sizeof flash);
    groove_screen_init(); tick(5);
    const int cap = (int)(sizeof flash / 4096) - 11 >= 4 ? 64 : ((int)(sizeof flash / 4096) - 11 > 0 ? ((int)(sizeof flash / 4096) - 11) * 16 : 0);
    cmd(0x22, 0); CHECK(last_n == 9 && last_big[5] == 0x62 && last_big[6] == cap && last_big[7] == 0, "status: capacity %d, none stored (%d %d %d)", cap, last_big[5], last_big[6], last_big[7]);
    uint8_t pl[MS1_WAVE_PAYLOAD], rd[MS1_WAVE_PAYLOAD];
    /* a program in slot 5 first: waves must not disturb it */
    fm1_app_sysex((uint8_t[]){0xF0, 0x7D, 'M', 'S', '1', 1, 5, 0xF7}, 8); tick(3); cmd(0x22, 1);
    cmd(5, 5); const uint8_t pc0 = last_big[7], pc1 = last_big[8], pc2 = last_big[9]; CHECK(last_big[5] == 0x45 && (pc2 & 0x40), "program 5 stored (%02x%02x%02x)", pc0, pc1, pc2);
    if (cap == 0) {
        payload(7, pl); put_wave(7, pl); CHECK(last_n == 8 && last_big[5] == 0x7F, "no room: the upload is refused (reply %02x)", last_big[5]);
        printf(fails ? "FAILED (%d)\n" : "waves_app_test OK (small flash: refused)\n", fails); return fails != 0;
    }
    payload(7, pl); put_wave(7, pl); CHECK(last_n == 8 && last_big[5] == 0x60 && last_big[6] == 7, "upload accepted (%02x %02x)", last_big[5], last_big[6]);
    CHECK(ms1_wave_read(7, rd) == 0 && !memcmp(rd, pl, sizeof rd), "read back from the queue");
    cmd(0x22, 1); CHECK(last_big[6] == cap && last_big[7] == 1, "one wave stored (%d)", last_big[7]);
    cmd(0x23, 7); uint32_t s = sum_of(pl); CHECK(last_big[5] == 0x63 && last_big[7] == (s & 127) && last_big[8] == ((s >> 7) & 127) && last_big[9] == ((s >> 14) & 127), "verify checksum matches");
    { uint8_t d[203 + 7], h1[256]; size_t n1; cmd(0x24, 7); n1 = big_n; memcpy(h1, big_msg, n1); CHECK(n1 == 128 && h1[5] == 0x64, "read-back first half is within 128 bytes (%d)", (int)n1);
      for (unsigned g = 0; g < 15; g++) for (unsigned j = 0; j < 7; j++) d[g * 7 + j] = (uint8_t)((h1[7 + g * 8 + 1 + j] & 127) | (((h1[7 + g * 8] >> j) & 1) << 7));
      cmd(0x25, 7); CHECK(big_n == 120 && big_msg[5] == 0x65, "second half (%d)", (int)big_n);
      for (unsigned g = 0; g < 14; g++) for (unsigned j = 0; j < 7; j++) d[(15 + g) * 7 + j] = (uint8_t)((big_msg[7 + g * 8 + 1 + j] & 127) | (((big_msg[7 + g * 8] >> j) & 1) << 7));
      CHECK(!memcmp(d, pl, 203), "read-back carries the stored wave"); }
    CHECK(!memcmp(flash + (8 + 3) * 4096 + 7 * 256, "MS1W", 4), "record is in the flash image");
    cmd(0x23, 8); CHECK(last_big[7] == 0 && last_big[8] == 0 && last_big[9] == 0, "an empty wave verifies as 0");
    /* power cycle: the app starts again on the same flash */
    groove_screen_init(); tick(5); cmd(0x23, 7); CHECK(last_big[7] == (s & 127) && last_big[8] == ((s >> 7) & 127), "wave survives a restart");
    cmd(5, 5); CHECK(last_big[7] == pc0 && last_big[8] == pc1 && last_big[9] == pc2, "program 5 untouched");
    /* all 64 */
    for (unsigned n = 0; n < (unsigned)cap; ++n) { payload(n, pl); put_wave(n, pl); if (last_big[5] != 0x60) { CHECK(0, "wave %u refused (%02x)", n, last_big[5]); break; } }
    cmd(0x22, 1); CHECK(last_big[7] == cap, "%d stored (%d)", cap, last_big[7]);
    for (unsigned n = 0; n < (unsigned)cap; n += 9) { payload(n, pl); CHECK(ms1_wave_read(n, rd) == 0 && !memcmp(rd, pl, sizeof rd), "wave %u reads back", n); }
    cmd(5, 5); CHECK(last_big[7] == pc0 && last_big[8] == pc1 && last_big[9] == pc2, "program 5 still untouched after 64 uploads");
    /* a damaged record reads as empty */
    flash[(8 + 3) * 4096 + 10 * 256 + 40] ^= 0x10; cmd(0x23, 10); CHECK(last_big[7] == 0 && last_big[8] == 0, "a corrupted record is ignored"); cmd(0x22, 0); CHECK(last_big[7] == cap - 1, "count drops by one (%d)", last_big[7]);
    cmd(0x21, 3); CHECK(last_big[5] == 0x61, "clear wave 3"); cmd(0x22, 1); CHECK(last_big[7] == cap - 2, "two fewer (%d)", last_big[7]);
    cmd(0x21, 127); CHECK(last_big[5] == 0x61, "clear all"); cmd(0x22, 1); CHECK(last_big[7] == 0, "none stored (%d)", last_big[7]);
    cmd(5, 5); CHECK(last_big[7] == pc0 && last_big[8] == pc1 && last_big[9] == pc2, "program 5 untouched at the end");
    /* wrong number, wrong length */
    payload(1, pl); put_wave(70, pl); CHECK(last_big[5] == 0x7F, "wave 70 is refused"); last_n = 0; { uint8_t bad[100] = {0xF0, 0x7D, 'M', 'S', '1', 0x20, 1}; bad[99] = 0xF7; fm1_app_sysex(bad, 100); tick(3); } CHECK(last_n == 0, "a short upload gets no reply and stores nothing"); cmd(0x22, 1); CHECK(last_big[7] == 0, "still none");
    printf(fails ? "FAILED (%d)\n" : "waves_app_test OK\n", fails); return fails != 0;
}

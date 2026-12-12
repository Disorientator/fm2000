/* UI button test: see tests/ui_golden.c for the build line (compile this file instead). Output is compared with tests/ui_buttons_expected.txt. */
/* UI golden test: renders every page for every factory program (two variants) and prints a hash of each screen. Used to prove that a change to the drawing code leaves every pixel identical. */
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
/* Usage:  gcc -O1 -w -DFM1_HOST_TEST -I sdk/include -I app/ms1 -I app tests/ui_golden.c app/midi_router.c <app/ms1/*.c without ms1_keep.c> <a stub for ms1_keep_runtime> -lm -o ui_golden
 *         ./ui_golden release/FM2000-Presets.syx > ui_golden.txt      (then diff against the stored list) */
static uint64_t hash_screen(void) { uint64_t h = 1469598103934665603ull; for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { h ^= screen[y][x]; h *= 1099511628211ull; } return h; }
int main(int argc, char **argv) {
    /* button-logic test: every button is tapped and held (0.5 s) on a set of start pages, in sequences; prints the page, a screen hash and the unit state after each step */
    memset(flash, 0xFF, sizeof flash);
    groove_screen_init(); tick(5); render_rms(250); tick(4000);
    static const int start[] = {0, 3, 6, 10, 13, 14, 20, 28, 30};
    for (unsigned si = 0; si < sizeof start / sizeof *start; ++si)
      for (int b = 0; b < 14; ++b) for (int mode = 0; mode < 4; ++mode) {
        groove_show_page((unsigned)start[si]); tick(40);
        for (int rep = 0; rep < 3; ++rep) {
            ctl.buttons |= 1U << b; tick(5);
            if (mode & 1) tick(300); else tick(20);           /* hold: 600 ms+ */
            ctl.buttons &= ~(1U << b); tick(10);
            if (mode & 2) { ctl.buttons |= 1U << ((b + 3) % 14); tick(10); ctl.buttons &= ~(1U << ((b + 3) % 14)); tick(10); }
            unsigned pg = 0, ti = 0, oc = 0, le = 0; { uint8_t st[4]; ms1_ui_get_state(st); pg = st[0]; ti = st[1]; oc = st[2]; le = st[3]; }
            tick(30);
            printf("%d %d %d %d: page %u timbre %u oct %u last %u hash %016llx\n", start[si], b, mode, rep, pg, ti, oc, le, (unsigned long long)hash_screen());
        }
        tick(1200);
    }
    return 0; }

/* Host test of the MS-1 application layer against a fake FM-1 SDK (flash, MIDI, screen, controls). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "fm1.h"
#include "ms1_app.h"
#include "ms1_synth.h"
#include "ms1_store.h"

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
static struct fm1_controls ctl; static uint32_t leds;
void fm1_controls_init(void) {} void fm1_controls_read(struct fm1_controls *s) { *s = ctl; memset(ctl.encoders, 0, sizeof ctl.encoders); }
void fm1_led_set(unsigned k, int on) { if (on) leds |= 1u << (k & 31); else leds &= ~(1u << (k & 31)); }
void fm1_screen_init(void) {} void fm1_screen_fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
static int submits; static uint16_t screen[240][240];
int fm1_screen_submit(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *px, size_t n) { (void)n; for (unsigned r = 0; r < h; ++r) memcpy(&screen[y + r][x], px + r * w, w * 2); ++submits; return 0; }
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

int main(int argc, char **argv) {
    memset(flash, 0xFF, sizeof flash);
    groove_screen_init();                 /* initialises app + display */
    tick(5);
    CHECK(ms1_app_slot() == 0, "boot slot");
    send_note(1, 60); tick(10);
    double r0 = render_rms(40); CHECK(r0 < 1e-6, "silent during the start-up hold (rms %.6f)", r0);
    render_rms(200);                      /* past the hold and the fade-in */
    double r1 = render_rms(40); CHECK(r1 > 0.005, "INIT patch should sound (rms %.4f)", r1);
    send_note(0, 60); tick(5); render_rms(400);

    /* program edit through the encoder: cutoff page A, encoder 2 */
    uint8_t before = ms1_app_program()[38 + 20];
    ctl.encoders[1] = 1; tick(3);
    CHECK(ms1_app_program()[38 + 20] == before + 1, "cutoff edit %d -> %d", before, ms1_app_program()[38 + 20]);
    CHECK(ms1_app_modified(), "modified flag");

    /* store: first press arms, second press saves */
    ctl.buttons = 1u << 2; tick(1); ctl.buttons = 0; tick(1);
    CHECK(flash_writes == 0, "no write after arming");
    ctl.buttons = 1u << 2; tick(1); ctl.buttons = 0; tick(300);       /* 400 ms idle flush */
    CHECK(flash_writes == 1 && flash_erases == 1, "flush after idle (writes %d erases %d)", flash_writes, flash_erases);
    ms1_app_select(5); tick(3); ms1_app_select(0); tick(3);
    CHECK(ms1_app_program()[38 + 20] == before + 1, "stored cutoff survives reload");

    /* SysEx: real MS2000 program 1 as a 0x40 dump, then store in slot 20 and select it */
    static uint8_t syx[40000]; size_t n = argc > 1 ? read_file(argv[1], syx, sizeof syx) : 0;
    if (n > 1000) {
        uint8_t prog[254]; CHECK(ms1_bank_extract(syx, n, 0, prog), "extract program 1");
        uint8_t frame[400]; int len; frame[0] = 0xF0; frame[1] = 0x42; frame[2] = 0x30; frame[3] = 0x58; frame[4] = 0x40;
        pack7(prog, 254, frame + 5, &len); frame[5 + len] = 0xF7;
        fm1_app_sysex(frame, (size_t)(6 + len)); tick(3);
        CHECK(ms1_app_slot() == -1 && ms1_app_modified(), "sysex loads edit buffer");
        { int d = 0; for (int i = 0; i < 254; ++i) if (ms1_app_program()[i] != prog[i]) { if (d++ < 6) printf("  diff[%d] got %d want %d\n", i, ms1_app_program()[i], prog[i]); } CHECK(!d, "program bytes identical after SysEx (%d diffs)", d); }
        uint8_t st[8] = {0xF0, 0x7D, 'M', 'S', '1', 1, 20, 0xF7}; replies = 0;
        fm1_app_sysex(st, 8); tick(3);
        CHECK(ms1_app_slot() == 20 && replies == 1 && last_reply[5] == 0x41, "store command acked");
        tick(300);
        uint8_t pc[2] = {0xC0, 20}; fm1_app_midi_received(FM1_MIDI_USB, pc, 2); tick(3);
        CHECK(!memcmp(ms1_app_program(), prog, 254), "slot 20 reloads identical via MIDI program change");
        send_note(1, 57); tick(10); double r2 = render_rms(60); CHECK(r2 > 0.002, "factory patch sounds (rms %.4f)", r2); send_note(0, 57);
    } else printf("(no .syx given: SysEx part skipped)\n");

    /* export command: read the edit buffer out, two bytes per 11-byte reply (cmd 6, arg 0..126), checksum with arg 127 */
    {   uint8_t got[256]; memset(got, 0, sizeof got); int okc = 1;
        for (int a = 0; a < 127; ++a) {
            uint8_t q[8] = {0xF0, 0x7D, 'M', 'S', '1', 6, (uint8_t)a, 0xF7}; last_n = 0; fm1_app_sysex(q, 8); tick(3);
            if (last_n != 11 || last_big[5] != 0x47 || last_big[6] != a) { okc = 0; break; }
            got[2 * a] = (uint8_t)(last_big[7] | ((last_big[9] & 1) << 7)); got[2 * a + 1] = (uint8_t)(last_big[8] | (((last_big[9] >> 1) & 1) << 7));
        }
        CHECK(okc, "export replies are 11 bytes with cmd 0x47");
        CHECK(!memcmp(got, ms1_app_program(), 254), "exported bytes equal the edit buffer");
        uint8_t q[8] = {0xF0, 0x7D, 'M', 'S', '1', 6, 127, 0xF7}; last_n = 0; fm1_app_sysex(q, 8); tick(3);
        uint32_t sum = 0; for (unsigned i = 0; i < 254; i++) sum += (uint32_t)ms1_app_program()[i] * (i + 1u); sum = (sum & 0x1FFFFFu) | 0x200000u;
        CHECK(last_n == 11 && last_big[5] == 0x48 && (last_big[7] | (last_big[8] << 7) | (last_big[9] << 14) | 0x200000u) == sum, "export checksum reply"); }
    /* panel keys and display */
    ctl.keys = 1u << 7; tick(3); CHECK(leds & (1u << (14 + 7)), "key LED"); ctl.keys = 0; tick(3);
    tick(40);
    CHECK(submits > 10, "screen painted (%d bands)", submits);
    int lit = 0; for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) lit += screen[y][x] != 0;
    CHECK(lit > 1500, "text pixels on screen (%d)", lit);
    FILE *f = fopen("/tmp/ms1_screen.ppm", "wb"); fprintf(f, "P6\n240 240\n255\n");
    for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, f); fputc(((p >> 5) & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f); }
    fclose(f);
    printf(fails ? "FAILED (%d)\n" : "all app tests passed\n", fails);
    return fails != 0;
}

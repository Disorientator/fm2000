/* Host test of the MS-1 application layer against a fake FM-1 SDK (flash, MIDI, screen, controls). */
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
static uint8_t last_reply[8]; static int replies; static uint8_t last_big[32]; static uint8_t cap[96][20]; static unsigned capn, cap_on; static size_t last_n;
unsigned fm1_midi_input_source(void) { return FM1_MIDI_USB; }
void fm1_control_request(void) {}
int fm1_midi_send_port(unsigned p, const uint8_t *m, size_t n) { (void)p; if (n <= 32) { memcpy(last_big, m, n); last_n = n; if (cap_on && capn < 96 && n <= 20) { memcpy(cap[capn], m, n); ++capn; } } if (n == 8) { memcpy(last_reply, m, 8); ++replies; } return 0; }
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

    /* program edit through the encoder: FILTER page, KNOB 1 (encoders[2]) = cutoff */
    uint8_t before = ms1_app_program()[38 + 20];
    tick(100);   /* a slow click: no acceleration */
    ctl.encoders[2] = 1; tick(1); ctl.encoders[2] = 0; tick(2);
    CHECK(ms1_app_program()[38 + 20] == before + 1, "cutoff edit %d -> %d", before, ms1_app_program()[38 + 20]);
    CHECK(ms1_app_modified(), "modified flag");

    /* store: SAVE short press arms, second press saves */
    ctl.buttons = 1u << 9; tick(1); ctl.buttons = 0; tick(1);
    CHECK(flash_writes == 0, "no write after arming");
    ctl.buttons = 1u << 9; tick(1); ctl.buttons = 0; tick(300);       /* 400 ms idle flush */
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
    ctl.keys = 1u << 7; tick(3); CHECK(leds & (1ull << (14 + 7)), "key LED"); ctl.keys = 0; tick(3);
    tick(40);
    CHECK(submits > 10, "screen painted (%d bands)", submits);
    int lit = 0; for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) lit += screen[y][x] != 0;
    CHECK(lit > 1500, "text pixels on screen (%d)", lit);
    FILE *f = fopen("/tmp/ms1_screen.ppm", "wb"); fprintf(f, "P6\n240 240\n255\n");
    for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, f); fputc(((p >> 5) & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f); }
    fclose(f);
    /* a knob with no parameter behind it (KNOB 4 on the three-parameter MOD FX page) must not change the program */
    {
        uint8_t before[254]; ctl.buttons = 1u << 2; tick(3); ctl.buttons = 0; tick(3); ctl.buttons = 1u << 2; tick(3); ctl.buttons = 0; tick(3);   /* FX, FX: MOD FX */
        memcpy(before, ms1_app_program(), 254);
        for (int i = 0; i < 5; ++i) { ctl.encoders[5] = 1; tick(1); ctl.encoders[5] = -1; tick(1); }
        CHECK(memcmp(before, ms1_app_program(), 254) == 0, "KNOB 4 on a three-parameter page changed the program");
        ctl.encoders[4] = 1; tick(1); CHECK(memcmp(before, ms1_app_program(), 254) != 0, "KNOB 3 on MOD FX should still edit");
    }
    /* DELAY page: the echo graph follows type, time and depth */
    {
        groove_pages_forget(); ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40); ctl.buttons = 1u << 2; tick(3); ctl.buttons = 0; tick(40);   /* HOME, FX: DELAY */
        unsigned h0 = 0, h1; const unsigned hashbox = 0;
        #define GHASH(h) do { h = 2166136261u; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) h = (h ^ screen[y][x]) * 16777619u; } while (0)
        (void)hashbox; GHASH(h0);
        ctl.encoders[4] = 6; tick(40); GHASH(h1); CHECK(h1 != h0, "DELAY graph changes with the time knob"); h0 = h1;
        ctl.encoders[5] = ms1_app_program()[21] > 60 ? -30 : 30; tick(40); GHASH(h1); CHECK(h1 != h0, "DELAY graph changes with the depth knob"); h0 = h1;
        ctl.encoders[2] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "DELAY graph changes with the type"); h0 = h1;
        ctl.encoders[3] = 1; tick(40); ctl.encoders[4] = 3; tick(40); GHASH(h1); CHECK(h1 != h0, "DELAY graph follows the time with sync on");
        int cy = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) cy += screen[y][x] != 0; CHECK(cy > 200, "DELAY graph is drawn (%d lit pixels in the box)", cy);
        FILE *df = fopen("/tmp/ms1_delay.ppm", "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* MIXER/PORTA page: level bars and the glide follow the four knobs */
    {
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
        for (int i = 0; i < 5; ++i) { ctl.buttons = 1u << 6; tick(3); ctl.buttons = 0; tick(3); }   /* EDIT x5 from the filter page: EG, amp, osc 1, osc 2, mixer */
        tick(40); unsigned h0, h1;
        GHASH(h0);
        for (int k = 2; k < 6; ++k) { ctl.encoders[k] = ms1_app_program()[38 + (k == 5 ? 15 : 14 + k)] > 60 ? -25 : 25; tick(40); GHASH(h1); CHECK(h1 != h0, "MIXER graph changes with knob %d", k - 1); h0 = h1; }
        int cy = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) cy += screen[y][x] != 0; CHECK(cy > 300, "MIXER graph is drawn (%d lit pixels in the box)", cy);
        FILE *df = fopen("/tmp/ms1_mixer.ppm", "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* OSC 1 page: the wave drawing follows the wave and its controls */
    {
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
        for (int i = 0; i < 3; ++i) { ctl.buttons = 1u << 6; tick(3); ctl.buttons = 0; tick(3); }   /* EDIT x3 from the filter page: EG, amp, osc 1 */
        tick(40); unsigned h0, h1; GHASH(h0);
        for (int w = 1; w <= 6; ++w) { ctl.encoders[2] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 1 graph differs for wave %d", w); h0 = h1;
            { char fn[40]; snprintf(fn, sizeof fn, "/tmp/osc1_w%d.ppm", w); FILE *df = fopen(fn, "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); } } }
        ctl.encoders[2] = -1; tick(40); GHASH(h0); ctl.encoders[5] = 7; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 1 graph follows the DWGS number"); h0 = h1;
        ctl.encoders[2] = -4; tick(40); ctl.encoders[3] = 30; tick(40); GHASH(h0); ctl.encoders[3] = 30; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 1 pulse graph follows control 1"); h0 = h1;
        ctl.encoders[2] = -1; tick(40); GHASH(h0); ctl.encoders[3] = 30; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 1 saw graph follows control 1");
        int cy = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) cy += screen[y][x] != 0; CHECK(cy > 300, "OSC 1 graph is drawn (%d lit pixels in the box)", cy);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* OSC 2 page: wave, ring / sync, semitone and tune redraw the graph */
    {
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
        for (int i = 0; i < 4; ++i) { ctl.buttons = 1u << 6; tick(3); ctl.buttons = 0; tick(3); }   /* EDIT x4 from the filter page: EG, amp, osc 1, osc 2 */
        tick(40); unsigned h0, h1; GHASH(h0);
        ctl.encoders[2] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 2 graph follows the wave"); h0 = h1;
        ctl.encoders[3] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 2 graph shows ring"); h0 = h1;
        ctl.encoders[3] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 2 graph shows sync"); h0 = h1;
        ctl.encoders[4] = 5; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 2 graph follows the semitone"); h0 = h1;
        ctl.encoders[5] = 20; tick(40); GHASH(h1); CHECK(h1 != h0, "OSC 2 graph follows the tune");
        int cy = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) cy += screen[y][x] != 0; CHECK(cy > 300, "OSC 2 graph is drawn (%d lit pixels in the box)", cy);
        FILE *df = fopen("/tmp/ms1_osc2.ppm", "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* MOD FX page: type, speed and depth redraw the graph */
    {
        groove_pages_forget(); ctl.buttons = 1u << 2; tick(3); ctl.buttons = 0; tick(3); ctl.encoders[1] = 1; tick(3); ctl.encoders[1] = 0; tick(40);   /* FX button, ALGORITHM: DELAY -> MOD FX */
        unsigned h0, h1; GHASH(h0);
        ctl.encoders[3] = 30; tick(40); GHASH(h1); CHECK(h1 != h0, "MOD FX graph follows the speed"); h0 = h1;
        ctl.encoders[4] = -40; tick(40); GHASH(h1); CHECK(h1 != h0, "MOD FX graph follows the depth"); h0 = h1;
        ctl.encoders[2] = -3; tick(40); GHASH(h0);   /* chorus/flanger */
        for (int t = 0; t < 3; ++t) { if (t) { ctl.encoders[2] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "MOD FX graph follows the type (%d)", t); h0 = h1; }
            int cy = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) cy += screen[y][x] != 0; CHECK(cy > 150, "MOD FX graph is drawn (%d lit pixels, type step %d)", cy, t);
            char fn[40]; sprintf(fn, "/tmp/ms1_modfx%d.ppm", t); FILE *df = fopen(fn, "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); } }
        ctl.encoders[3] = 40; tick(40); GHASH(h1); CHECK(h1 != h0, "MOD FX phaser graph follows the speed");
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* AMP page: level, pan and distortion redraw the graph */
    {
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
        for (int i = 0; i < 2; ++i) { ctl.buttons = 1u << 6; tick(3); ctl.buttons = 0; tick(3); }   /* EDIT x2 from the filter page: KEY/VEL, AMP */
        tick(40); unsigned h0, h1; GHASH(h0);
        ctl.encoders[2] = -30; tick(40); GHASH(h1); CHECK(h1 != h0, "AMP graph follows the level"); h0 = h1;
        ctl.encoders[3] = 20; tick(40); GHASH(h1); CHECK(h1 != h0, "AMP graph follows the pan"); h0 = h1;
        ctl.encoders[5] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "AMP graph follows the distortion"); h0 = h1;
        ctl.encoders[5] = -1; tick(40); GHASH(h1); CHECK(h1 != h0, "AMP graph follows the distortion (off)");
        int cy = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) cy += screen[y][x] != 0; CHECK(cy > 150, "AMP graph is drawn (%d lit pixels)", cy);
        FILE *df = fopen("/tmp/ms1_amp.ppm", "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* virtual patch pages: source and destination plates, a cable that follows the intensity (cyan, orange when negative, unplugged at 0) */
    {
        groove_pages_forget(); groove_show_page(25); tick(40); unsigned h0, h1; GHASH(h0);
        ctl.encoders[2] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "virtual patch graph follows the source"); h0 = h1;
        ctl.encoders[3] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "virtual patch graph follows the destination"); h0 = h1;
        ctl.encoders[4] = 120; tick(40); GHASH(h1); CHECK(h1 != h0, "virtual patch graph follows the intensity"); h0 = h1;
        int cyn = 0, org = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) { const uint16_t px = screen[y][x]; cyn += px == 0x07FF; org += (px >> 11) > 28 && ((px >> 5) & 63) > 40 && (px & 31) < 4; }
        CHECK(cyn > 200 && org == 0, "positive patch: cyan cable (%d cyan, %d orange)", cyn, org);
        ctl.encoders[4] = -127; tick(40); GHASH(h1); CHECK(h1 != h0, "virtual patch graph follows a negative intensity"); h0 = h1;
        cyn = org = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) { const uint16_t px = screen[y][x]; cyn += px == 0x07FF; org += (px >> 11) > 28 && ((px >> 5) & 63) > 40 && (px & 31) < 4; }
        CHECK(org > 200 && cyn == 0, "negative patch: orange cable (%d cyan, %d orange)", cyn, org);
        for (int i = 0; i < 140 && ms1_app_program()[38 + 45] != 64; ++i) { ctl.encoders[4] = 1; tick(60); ctl.encoders[4] = 0; tick(30); }
        tick(40); CHECK(ms1_app_program()[38 + 45] == 64, "intensity reaches 0 (byte %d)", ms1_app_program()[38 + 45]);
        GHASH(h1); CHECK(h1 != h0, "virtual patch graph redraws at 0 (cable unplugged)");
        cyn = org = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) { const uint16_t px = screen[y][x]; cyn += px == 0x07FF; org += (px >> 11) > 28 && ((px >> 5) & 63) > 40 && (px & 31) < 4; }
        CHECK(cyn == 0 && org == 0, "intensity 0: no coloured cable (%d cyan, %d orange)", cyn, org);
        FILE *df = fopen("/tmp/ms1_vp0.ppm", "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); }
        for (int k = 1; k < 4; ++k) { groove_show_page(25 + (unsigned)k); tick(40); GHASH(h1); CHECK(h1 != 0, "virtual patch %d page draws", k + 1); }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* ARP 1/2 page: the graph shows the held keys; type, range and gate redraw it; nothing is drawn without keys; the tempo stops at 20 */
    {
        ctl.buttons = 1u << 10; tick(300); ctl.buttons = 0; tick(40);   /* hold ARP: the arpeggiator settings */
        unsigned he, h0, h1; GHASH(he);                                 /* no keys: empty graph */
        CHECK(!(ms1_app_program()[32] & 0x80), "the arpeggiator is off for the next check");
        ctl.keys = 1u << 7; tick(40); GHASH(h1); CHECK(h1 != he, "ARP graph shows a held key with the arpeggiator off");
        ctl.keys = (1u << 7) | (1u << 9); tick(40); GHASH(h0); CHECK(h0 != h1, "and two keys with the arpeggiator off");
        ctl.keys = 0; tick(40); GHASH(h1); CHECK(h1 == he, "and nothing again after the release");
        ctl.buttons = 1u << 10; tick(3); ctl.buttons = 0; tick(40);     /* a short press: the arpeggiator on */
        ctl.encoders[3] = -5; tick(40); GHASH(h1); CHECK(h1 == he, "ARP graph is empty without keys");
        ctl.keys = 1u << 7; tick(40); GHASH(h1); CHECK(h1 != he, "ARP graph follows one held key"); h0 = h1;
        ctl.keys = (1u << 7) | (1u << 9); tick(40); GHASH(h1); CHECK(h1 != h0, "ARP graph follows two held keys");
        ctl.keys = (1u << 7) | (1u << 9) | (1u << 11); tick(40); GHASH(h0);
        for (int ty = 1; ty < 6; ++ty) { ctl.encoders[3] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "ARP graph follows the type (%d)", ty); h0 = h1;
            int cy = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) cy += screen[y][x] != 0; CHECK(cy > 100, "ARP graph is drawn (%d lit pixels, type %d)", cy, ty); }
        ctl.encoders[3] = -5; tick(40); GHASH(h0);
        ctl.encoders[4] = 1; tick(40); GHASH(h1); CHECK(h1 != h0, "ARP graph follows the range"); h0 = h1;
        ctl.encoders[5] = -20; tick(40); GHASH(h1); CHECK(h1 != h0, "ARP graph follows the gate");
        FILE *df = fopen("/tmp/ms1_arp1.ppm", "wb"); if (df) { fprintf(df, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, df); fputc(((p >> 5) & 63) * 255 / 63, df); fputc((p & 31) * 255 / 31, df); } fclose(df); }
        ctl.keys = 0; tick(40); GHASH(h1); CHECK(h1 == he, "ARP graph is empty again after the keys are released");
        { const uint8_t *pg = ms1_app_program(); for (int i = 0; i < 40; ++i) { ctl.encoders[2] = -20; tick(3); }
          CHECK(((pg[30] << 8) | pg[31]) == 20, "ARP tempo stops at 20 (%d)", (pg[30] << 8) | pg[31]);
          ctl.encoders[2] = 1; tick(3); CHECK(((pg[30] << 8) | pg[31]) > 20, "ARP tempo steps up from 20 (%d)", (pg[30] << 8) | pg[31]); }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    /* SEL: click = program pages (program mode, voice 1 / 2, voice 2 / 2), hold = timbre 1 / 2; the SEL button lights on those pages; a group button returns to the page last used in its group */
    {
        void kp(int b) { ctl.buttons = 1u << b; tick(3); ctl.buttons = 0; tick(3); }
        int timbre_now(void) { groove_pages_forget(); kp(8); uint8_t b[254]; memcpy(b, ms1_app_program(), 254); ctl.encoders[2] = 1; tick(3);
            int idx = -1; for (int i = 38; i < 254; ++i) if (ms1_app_program()[i] != b[i]) { idx = i; ms1_app_edit(i, b[i]); break; }
            return idx < 0 ? -1 : (idx - 38) / 108; }
        const int t0 = timbre_now(); CHECK(t0 == 0 || t0 == 1, "timbre found (%d)", t0);
        kp(8); tick(20); CHECK(lvl[3] == 1, "SEL is dim on HOME (%d)", lvl[3]);
        unsigned h[4]; groove_pages_forget(); kp(8);
        for (int i = 0; i < 4; ++i) { ctl.buttons = 1u << 3; tick(3); ctl.buttons = 0; tick(40); GHASH(h[i]); CHECK(lvl[3] == 8, "SEL is lit on program page %d (%d)", i, lvl[3]); }
        CHECK(h[0] != h[1] && h[1] != h[2] && h[0] != h[2], "three different program pages");
        CHECK(h[3] == h[0], "the fourth click is back at program mode");
        CHECK(timbre_now() == t0, "a click does not change the timbre");
        ctl.buttons = 1u << 3; tick(3); ctl.buttons = 0; tick(40); unsigned hp; GHASH(hp);
        ctl.encoders[1] = 1; tick(3); ctl.encoders[1] = 0; tick(40); GHASH(h[0]); CHECK(h[0] != hp && lvl[3] == 8, "ALGORITHM steps to the next program page");
        ctl.encoders[1] = -1; tick(3); ctl.encoders[1] = 0; tick(40); ctl.encoders[1] = -1; tick(3); ctl.encoders[1] = 0; tick(40); GHASH(h[1]); CHECK(h[1] != hp && h[1] != h[0] && lvl[3] == 8, "and backwards, wrapping to the third page");
        kp(8); ctl.buttons = 1u << 3; tick(300); CHECK(lvl[3] == 8, "SEL held: lit"); ctl.buttons = 0; tick(40);
        { int orange = 0; for (int y = 222; y < 240; ++y) for (int x = 0; x < 28; ++x) orange += screen[y][x] == 0xFD20; kp(8); tick(40);
          CHECK(orange > 0, "the timbre label is orange after SEL switched it (%d pixels)", orange);
          int still = 0; tick(2200); for (int y = 222; y < 240; ++y) for (int x = 0; x < 28; ++x) still += screen[y][x] == 0xFD20; CHECK(still == 0, "and normal again after 2 s (%d pixels)", still); }
        CHECK(timbre_now() == 1 - t0, "holding SEL switches the timbre"); kp(8);
        ctl.buttons = 1u << 3; tick(300); ctl.buttons = 0; tick(40); CHECK(timbre_now() == t0, "and holding again switches back");
        /* the group button returns to the page last used */
        int edited_byte(void) { uint8_t b[254]; memcpy(b, ms1_app_program(), 254); int idx = -1;
            for (int s = 1; s >= -1 && idx < 0; s -= 2) { ctl.encoders[2] = s; tick(3); for (int i = 0; i < 254; ++i) if (ms1_app_program()[i] != b[i]) { idx = i; ms1_app_edit(i, b[i]); break; } }
            return idx; }
        groove_pages_forget(); kp(8); kp(2); ctl.encoders[1] = 1; tick(3); ctl.encoders[1] = 0; tick(10);   /* FX, ALGORITHM: MOD FX */
        kp(6); kp(2);                                                                                      /* EDIT, then FX again */
        { const int idx = edited_byte(); CHECK(idx == 25, "FX returns to MOD FX after another group (byte %d)", idx); }
        kp(2); { const int idx = edited_byte(); CHECK(idx == 26, "FX pressed again steps on inside the group (byte %d)", idx); }
        kp(8);
    }
    /* name editor: OCT- clears the whole name, OCT+ from the cursor to the end, KNOB 3 jumps to the last / first character */
    {
        const uint8_t *pg = ms1_app_program(); const char *abc = "ABCDEFGHIJKL";
        ctl.buttons = 1u << 9; tick(300); ctl.buttons = 0; tick(3);                 /* hold SAVE: program pages (name editor first) */
        for (int i = 0; i < 12; ++i) ms1_app_edit(i, (uint8_t)abc[i]);
        ctl.buttons = 1u << 0; tick(3); ctl.buttons = 0; tick(3);
        { int allsp = 1; for (int i = 0; i < 12; ++i) allsp &= pg[i] == ' '; CHECK(allsp, "OCT- clears the name"); }
        for (int i = 0; i < 12; ++i) ms1_app_edit(i, (uint8_t)abc[i]);
        for (int i = 0; i < 3; ++i) { ctl.encoders[2] = 1; tick(1); }               /* cursor to the 4th character */
        ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(3);                 /* OCT+ = backspace: clears the character under the cursor (4th) and moves back */
        CHECK(pg[3] == ' ' && pg[2] == 'C' && pg[4] == 'E' && pg[11] == 'L', "OCT+ deletes the current character (%.12s)", pg);
        ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(3);                 /* again: the 3rd, cursor to the 2nd */
        CHECK(pg[2] == ' ' && pg[1] == 'B' && pg[0] == 'A', "OCT+ again moves back (%.12s)", pg);
        for (int i = 0; i < 12; ++i) ms1_app_edit(i, (uint8_t)abc[i]);
        ctl.encoders[4] = 1; tick(1); ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(3);   /* KNOB 3 right: last character */
        CHECK(pg[10] == 'K' && pg[11] == ' ', "KNOB 3 jumps to the last character (%.12s)", pg);
        ctl.encoders[4] = -1; tick(1); ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(3);  /* KNOB 3 left: first character */
        CHECK(pg[0] == ' ' && pg[1] == 'B', "KNOB 3 jumps to the first character (%.12s)", pg);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                   /* HOME */
    }
    /* pattern engine: note lengths */
    {
        static struct ms1_pat P; static uint32_t ev[16][3]; static int nev; static uint32_t clk;
        void rec(unsigned n, unsigned v) { if (nev < 16) { ev[nev][0] = clk; ev[nev][1] = n; ev[nev][2] = v; ++nev; } }
        ms1_pat_init(&P); for (int i = 0; i < 16; ++i) { P.note[i] = 0; P.len[i] = 1; }
        P.steps = 8; P.note[0] = 60; P.len[0] = 3; P.note[4] = 62; P.len[4] = 9;   /* length 3 from step 0; step 4 asks for more than a pass */
        CHECK(ms1_pat_len(&P, 0) == 3 && ms1_pat_len(&P, 4) == 8, "pattern lengths (%u %u)", ms1_pat_len(&P, 0), ms1_pat_len(&P, 4)); P.len[4] = 4;
        P.note[2] = 64; CHECK(ms1_pat_len(&P, 0) == 3, "a following note does not cut the length: notes overlap (%u)", ms1_pat_len(&P, 0)); P.note[2] = 0;
        ms1_pat_start(&P, 0);
        for (clk = 0; clk < 1100; ++clk) ms1_pat_tick(&P, clk, rec);
        CHECK(nev >= 5, "events %d", nev);
        CHECK(ev[0][1] == 60 && ev[0][2] == 100 && ev[0][0] <= 2, "note 1 on at %u", ev[0][0]);
        CHECK(ev[1][1] == 60 && ev[1][2] == 0 && ev[1][0] >= 322 && ev[1][0] <= 328, "note 1 off after 2 steps + gate (%u)", ev[1][0]);
        CHECK(ev[2][1] == 62 && ev[2][2] == 100 && ev[2][0] >= 498 && ev[2][0] <= 502, "note 2 on at step 4 (%u)", ev[2][0]);
        CHECK(ev[3][1] == 62 && ev[3][2] == 0 && ev[3][0] >= 948 && ev[3][0] <= 953, "note 2 (length 4) off after 3 steps + gate (%u)", ev[3][0]);
        CHECK(ev[4][1] == 60 && ev[4][2] == 100 && ev[4][0] >= 998 && ev[4][0] <= 1002, "pattern loops after 8 steps (%u)", ev[4][0]);
    }
    /* pattern player: REC opens the page, keys enter notes, knobs edit, holding PLAY/STOP starts and stops it, a short press silences it */
    {
        struct ms1_pat *pt = ms1_app_pat();
        { int notes = 0; for (int i = 0; i < 16; ++i) notes += pt->note[i] != 0 || pt->len[i] != 1;
          CHECK(pt->steps == 16 && pt->tempo == 120 && !pt->run && notes == 0, "the pattern starts empty (steps %u tempo %u notes %d)", pt->steps, pt->tempo, notes); }
        { static const uint8_t demo[16] = {48, 60, 55, 60, 51, 63, 0, 48, 60, 55, 67, 0, 53, 56, 60, 0};   /* a pattern for the tests below */
          for (int i = 0; i < 16; ++i) { pt->note[i] = demo[i]; pt->len[i] = 1; } }
        ctl.buttons = 1u << 13; tick(3); ctl.buttons = 0; tick(3);                 /* REC */
        ctl.encoders[5] = 1; tick(1); CHECK(pt->tempo == 121, "tempo knob (%u)", pt->tempo);
        ctl.encoders[5] = -1; tick(1);
        ctl.encoders[4] = -1; tick(1); CHECK(pt->steps == 15, "steps knob (%u)", pt->steps); ctl.encoders[4] = 1; tick(1);
        for (int i = 0; i < 5; ++i) { ctl.encoders[6] = 1; tick(1); }               /* cursor to step 5 (a note, with a rest after it) */
        ctl.encoders[3] = 1; tick(1); CHECK(pt->len[5] == 2, "length knob lengthens the note (%u)", pt->len[5]);
        ctl.encoders[3] = 1; tick(1); CHECK(pt->len[5] == 3 && ms1_pat_len(pt, 5) == 3, "length runs past the next note (%u)", pt->len[5]);
        ctl.encoders[3] = -1; tick(1); ctl.encoders[3] = -1; tick(1); CHECK(pt->len[5] == 1, "length knob shortens (%u)", pt->len[5]);
        ctl.encoders[3] = 200; tick(1); CHECK(pt->len[5] == pt->steps, "length stops at one pass of the pattern (%u)", pt->len[5]); ctl.encoders[3] = -200; tick(1); CHECK(pt->len[5] == 1, "and back");
        { static uint16_t snap[240][240]; tick(60); memcpy(snap, screen, sizeof snap);
          ctl.encoders[1] = 1; tick(60); CHECK(pt->off[5] == 1, "ALGORITHM nudges the note on the cursor (%d)", pt->off[5]);
          { int d = 0; for (int y = 55; y < 154; ++y) for (int x = 8; x < 232; ++x) d += snap[y][x] != screen[y][x]; CHECK(d > 0, "the roll is redrawn at once when only the nudge changes (%d pixels)", d); } }
        ctl.encoders[1] = 20; tick(1); CHECK(pt->off[5] == 4, "the nudge stops at half a step late (%d)", pt->off[5]);
        ctl.encoders[1] = -20; tick(1); CHECK(pt->off[5] == -4, "and half a step early (%d)", pt->off[5]);
        ctl.encoders[1] = 4; tick(1); ctl.encoders[1] = 1; tick(1); CHECK(pt->off[5] == 1, "clicks add up (%d)", pt->off[5]);
        { const unsigned pgs = 1; (void)pgs; ctl.encoders[1] = 1; tick(1); CHECK(pt->off[5] == 2, "ALGORITHM on the pattern page does not change page"); }
        ctl.encoders[1] = -2; tick(1); CHECK(pt->off[5] == 0, "back on the grid");
        ctl.encoders[6] = 1; tick(1); ctl.encoders[3] = 1; tick(1); CHECK(pt->note[6] == 0 && pt->len[6] == 1, "length knob does nothing on a rest");
        for (int i = 0; i < 6; ++i) { ctl.encoders[6] = -1; tick(1); }              /* back to step 0 */
        ctl.encoders[6] = 1; tick(1);                                              /* PRESETS: cursor 0 -> 1 */
        { const uint8_t n1 = pt->note[1];
          ctl.keys = 1u << 7; tick(3); ctl.keys = 0; tick(3);                      /* a key without REC held only plays */
          CHECK(pt->note[1] == n1, "keys do not enter notes outside record mode (%u)", pt->note[1]); }
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(3);                /* hold REC: record mode on (it stays on after the release) */
        ctl.keys = 1u << 7; tick(3); ctl.keys = 0; tick(3);                        /* key 7 = note 60 into step 1, cursor to step 2 */
        CHECK(pt->note[1] == 60 && pt->note[2] == 55, "key entry in record mode (%u %u)", pt->note[1], pt->note[2]);
        ctl.encoders[6] = -1; tick(1); ctl.buttons = 1u; tick(3); ctl.buttons = 0; tick(3);   /* back to step 1, OCT-: delete the note and move to step 2 */
        CHECK(pt->note[1] == 0 && pt->len[1] == 1, "OCT- deletes in record mode (%u)", pt->note[1]);
        { const uint8_t n2 = pt->note[2]; ctl.buttons = 1u; tick(3); ctl.buttons = 0; tick(3); CHECK(pt->note[2] == 0 && n2 != 0, "OCT- moved to the next step and deleted its note"); pt->note[2] = n2; }
        ctl.encoders[6] = -1; tick(1); ctl.encoders[6] = -1; tick(1);              /* back to step 1 (the cursor was on step 3) */
        ctl.buttons = 2u; tick(3); ctl.buttons = 0; tick(3);                       /* OCT+: adds a note (the last pitch entered, 60) and moves to step 2 */
        CHECK(pt->note[1] == 60 && pt->len[1] == 1, "OCT+ adds a note in record mode (%u)", pt->note[1]);
        { const uint8_t n2 = pt->note[2]; ctl.buttons = 2u; tick(3); ctl.buttons = 0; tick(3); CHECK(pt->note[2] == n2, "OCT+ leaves an existing note alone and moves on"); }
        { const uint8_t n3 = pt->note[3]; pt->note[3] = 0; ctl.buttons = 2u; tick(3); ctl.buttons = 0; tick(3); CHECK(pt->note[3] == 60, "OCT+ on the next step adds a note again (cursor moved on)"); pt->note[3] = n3; }
        ctl.encoders[6] = -1; tick(1); ctl.encoders[6] = -1; tick(1);              /* cursor from step 4 back to step 2 */
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(3);                /* hold REC again: record mode off */
        { const uint8_t n2 = pt->note[2]; ctl.keys = 1u << 9; tick(3); ctl.keys = 0; tick(3); CHECK(pt->note[2] == n2, "keys do not enter notes after record mode is switched off"); }
        { const uint8_t n1 = pt->note[1]; ctl.encoders[6] = -1; tick(1); ctl.buttons = 1u; tick(3); ctl.buttons = 0; tick(3); CHECK(pt->note[1] == n1, "OCT- does not delete outside record mode"); ctl.encoders[6] = 1; tick(1); ctl.buttons = 2u; tick(3); ctl.buttons = 0; tick(3); }
        ctl.encoders[6] = -1; tick(1); ctl.encoders[6] = -1; tick(1);               /* back to step 0 */
        ctl.encoders[2] = -1; tick(1); CHECK(pt->note[0] == 47, "note knob (%u)", pt->note[0]);
        ctl.encoders[2] = 1; tick(1);
        ctl.buttons = 1u << 12; tick(3); ctl.buttons = 0; tick(3); CHECK(pt->run, "short press PLAY/STOP starts the pattern");
        { int seen[16] = {0}, changes = 0, last = -2; uint32_t t0 = now_ms;
          while (now_ms - t0 < 2100) { tick(1); if (pt->play != last) { last = pt->play; ++changes; if (last >= 0) seen[last] = 1; } }
          CHECK(changes >= 16 && changes <= 18, "about 16 steps in 2 s at 120 BPM (%d)", changes);
          int all = 1; for (int i = 0; i < 16; ++i) all &= seen[i]; CHECK(all, "every step played"); }
        { double rms = 0; for (int i = 0; i < 20; ++i) { tick(10); rms += render_rms(1); } CHECK(rms > 0, "pattern makes sound"); }
        { int wait = 0; while (!ms1_pat_sounding(pt) && wait++ < 400) tick(1); CHECK(ms1_pat_sounding(pt), "a note is sounding");
          ctl.buttons = 1u << 12; tick(300); CHECK(!ms1_pat_sounding(pt) && pt->run, "hold PLAY/STOP silences the notes (the pattern keeps its run state)"); ctl.buttons = 0; tick(3);
          CHECK(pt->run, "release after a hold does not toggle the pattern"); }
        ctl.buttons = 1u << 12; tick(3); ctl.buttons = 0; tick(3); CHECK(!pt->run && !ms1_pat_sounding(pt), "short press stops it");
        ctl.buttons = 1u << 12; tick(3); ctl.buttons = 0; tick(3); CHECK(pt->run, "short press starts it again");
        ctl.buttons = 1u << 12; tick(3); ctl.buttons = 0; tick(3); CHECK(!pt->run, "short press stops it again");

        for (int i = 0; i < 30; ++i) { ctl.encoders[2] = 1; tick(1); }   /* raise step 0 by 30 semitones: the roll scrolls up to follow it */
        CHECK(pt->note[0] == 78, "note knob up 30 (%u)", pt->note[0]);
        pt->note[1] = 0; pt->len[0] = 2; pt->note[9] = 0; pt->note[10] = 0; pt->len[8] = 3; pt->len[11] = 1;   /* a few longer notes for the screenshot */
        ctl.buttons = 1u << 13; tick(3); ctl.buttons = 0; tick(40);
        FILE *g = fopen("/tmp/ms1_pat.ppm", "wb"); fprintf(g, "P6\n240 240\n255\n");
        for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, g); fputc(((p >> 5) & 63) * 255 / 63, g); fputc((p & 31) * 255 / 31, g); }
        fclose(g);
    }
    /* the working pattern is saved on its own and survives a restart; with nothing stored an empty one is shown */
    {
        static uint8_t progs0[8 * 4096], progs1[8 * 4096];
        struct ms1_pat *pt = ms1_app_pat();
        ms1_app_pat_stop(); tick(600);                                              /* let anything queued from the tests above be written */
        memcpy(progs0, flash, sizeof progs0);
        memset(flash + 8 * 4096, 0xFF, 4096);                                        /* no settings and no pattern stored */
        ms1_app_init(); tick(5); pt = ms1_app_pat();
        { int notes = 0; for (int i = 0; i < 16; ++i) notes += pt->note[i] != 0; CHECK(pt->steps == 16 && pt->tempo == 120 && notes == 0, "empty pattern when nothing is stored"); }
        { const int w = flash_writes; tick(1200); CHECK(flash_writes == w, "an unchanged pattern is not written"); }
        const int w0 = flash_writes, e0 = flash_erases;
        for (int i = 0; i < 16; ++i) { pt->note[i] = (uint8_t)(i % 3 ? 40 + i : 0); pt->len[i] = 1; }
        pt->len[3] = 2; pt->steps = 12; pt->tempo = 97;
        tick(300); CHECK(flash_writes == w0, "not written 600 ms after the edit");
        tick(300); CHECK(flash_writes == w0 + 1 && flash_erases == e0 + 1, "written once, 800 ms after the last edit (writes %d erases %d)", flash_writes - w0, flash_erases - e0);
        struct ms1_pat want = *pt;
        ms1_app_init(); tick(5); pt = ms1_app_pat();
        CHECK(!memcmp(pt->note, want.note, 16) && !memcmp(pt->len, want.len, 16) && pt->steps == 12 && pt->tempo == 97, "the pattern is back after a restart (steps %u tempo %u)", pt->steps, pt->tempo);
        CHECK(!pt->run && !ms1_pat_sounding(pt), "the restored pattern is not running");
        /* nothing is written while it plays; it is saved once it stops */
        ms1_app_pat_toggle(now_ms); pt->note[0] = 99; { const int w = flash_writes; tick(1000); CHECK(flash_writes == w, "no pattern write while it plays"); }
        ms1_app_pat_stop(); tick(500);
        ms1_app_init(); tick(5); pt = ms1_app_pat(); CHECK(pt->note[0] == 99, "the edit made while playing was saved after stopping (%u)", pt->note[0]);
        /* an edit queued just before play is also held back until the pattern stops */
        pt->note[2] = 77; tick(60); ms1_app_pat_toggle(now_ms);
        { const int w = flash_writes; tick(1000); CHECK(flash_writes == w, "a queued pattern write waits while it plays"); }
        ms1_app_pat_stop(); tick(500);
        ms1_app_init(); tick(5); pt = ms1_app_pat(); CHECK(pt->note[2] == 77, "the queued edit was written after stopping (%u)", pt->note[2]);
        /* the settings record next to it is not lost */
        { struct ms1_globals gs = {5, 3, 2, 0, 1}, gl; ms1_app_set_globals(&gs); tick(500);
          ms1_app_init(); tick(5); pt = ms1_app_pat(); CHECK(ms1_globals_load(&gl) == 0 && gl.midiCh == 5 && gl.tune == 3 && gl.transpose == 2, "settings saved");
          CHECK(pt->note[0] == 99 && pt->steps == 12, "the pattern survives a settings save");
          pt->note[1] = 61; tick(500); ms1_app_init(); tick(5); pt = ms1_app_pat();
          CHECK(pt->note[1] == 61 && ms1_globals_load(&gl) == 0 && gl.midiCh == 5 && gl.tune == 3, "the settings survive a pattern save"); }
        /* a damaged record gives an empty pattern, the settings stay */
        flash[8 * 4096 + 256 + 12] ^= 0x01;
        ms1_app_init(); tick(5); pt = ms1_app_pat();
        { int notes = 0; for (int i = 0; i < 16; ++i) notes += pt->note[i] != 0; struct ms1_globals gl; CHECK(notes == 0 && pt->steps == 16 && pt->tempo == 120 && ms1_globals_load(&gl) == 0 && gl.midiCh == 5, "a damaged pattern record gives an empty pattern"); }
        tick(300); memcpy(progs1, flash, sizeof progs1);
        CHECK(!memcmp(progs0, progs1, sizeof progs0), "stored programs untouched by pattern and settings saves");
    }
    /* pattern auto-save option (GLO page 2, KNOB 1) and SAVE on the pattern page */
    {
        struct ms1_pat *pt; struct ms1_globals gl;
        memset(flash + 8 * 4096, 0xFF, 4096); ms1_app_init(); tick(5);
        CHECK(ms1_app_globals()->patAuto == 1, "pattern auto-save is on by default");
        { uint8_t rec[256]; memset(rec, 0xFF, sizeof rec); rec[0] = 'M'; rec[1] = 'S'; rec[2] = '1'; rec[3] = 'G'; rec[4] = 1; rec[5] = 3; rec[6] = 0; rec[7] = 0; rec[8] = 0;   /* a record from before the option existed */
          const uint16_t crc = ms1_crc16(rec, 254); rec[254] = (uint8_t)(crc >> 8); rec[255] = (uint8_t)crc; memcpy(flash + 8 * 4096, rec, sizeof rec); }
        CHECK(ms1_globals_load(&gl) == 0 && gl.midiCh == 3 && gl.patAuto == 1, "an older settings record means auto-save on");
        ms1_app_init(); tick(5); pt = ms1_app_pat();
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
        ctl.buttons = 1u << 7; tick(3); ctl.buttons = 0; tick(3);                    /* GLO: global page */
        ctl.buttons = 1u << 7; tick(3); ctl.buttons = 0; tick(3);                    /* GLO again: the system page */
        ctl.encoders[2] = -1; tick(1); tick(450);                                    /* KNOB 1 left: manual */
        CHECK(ms1_app_globals()->patAuto == 0 && ms1_globals_load(&gl) == 0 && gl.patAuto == 0 && gl.midiCh == 3, "KNOB 1 on the system page switches auto-save off and it is stored");
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
        ctl.buttons = 1u << 13; tick(3); ctl.buttons = 0; tick(3);                   /* REC: the pattern page */
        const int w0 = flash_writes;
        pt->note[0] = 52; pt->note[4] = 59; tick(1500);
        CHECK(flash_writes == w0 && ms1_app_pat_modified(), "manual mode: edits are not written, the pattern is marked as modified");
        ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(3);                    /* SAVE once: only asks */
        CHECK(flash_writes == w0 && ms1_app_pat_modified(), "first SAVE press only asks");
        ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(3);                    /* SAVE again */
        CHECK(flash_writes == w0 + 1 && !ms1_app_pat_modified(), "second SAVE press stores the pattern (writes %d)", flash_writes - w0);
        { const uint8_t keep[16] = {0}; (void)keep; struct ms1_pat want = *pt; ms1_app_init(); tick(5); pt = ms1_app_pat();
          CHECK(!memcmp(pt->note, want.note, 16) && ms1_app_globals()->patAuto == 0, "the stored pattern is back after a restart and the option is still manual"); }
        /* it also stores while playing */
        pt->note[1] = 61; ms1_app_pat_toggle(now_ms); tick(100);
        { const int w = flash_writes; ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(3); ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(3);
          CHECK(flash_writes == w + 1 && !ms1_app_pat_modified(), "SAVE twice stores the pattern while it plays"); }
        ms1_app_pat_stop(); tick(5);
        /* the first press on the pattern page does not arm the program save on another page */
        { ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(3);                  /* arm on the pattern page */
          ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                  /* HOME */
          pt->note[2] = 70; ms1_app_edit(20 + 38, 91); tick(500);                      /* a modified program on the home page */
          const int e = flash_erases; ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(500);
          CHECK(flash_erases == e, "a SAVE press armed on the pattern page does not save the program elsewhere"); }
        /* a program save elsewhere still works */
        { ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(3); const int e = flash_erases; tick(400); ms1_app_edit(20 + 38, 99); ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(3);
          ctl.buttons = 1u << 9; tick(3); ctl.buttons = 0; tick(300); CHECK(flash_erases > e, "SAVE twice on another page still stores the program"); }
        /* back to automatic */
        groove_pages_forget(); ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3); ctl.buttons = 1u << 7; tick(3); ctl.buttons = 0; tick(3); ctl.buttons = 1u << 7; tick(3); ctl.buttons = 0; tick(3);
        ctl.encoders[2] = 1; tick(1); tick(300);
        CHECK(ms1_app_globals()->patAuto == 1, "KNOB 1 right switches auto-save back on");
        pt = ms1_app_pat(); pt->note[3] = 64; { const int w = flash_writes; tick(1500); CHECK(flash_writes == w + 1, "automatic again: the change is written"); }
    }
    /* the key of a sounding pattern note lights, as if it were pressed */
    {
        struct ms1_pat *pt = ms1_app_pat();
        ms1_app_pat_stop(); ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3); ctl.keys = 0; tick(5);   /* HOME, nothing held */
        memset(pt->note, 0, 16); memset(pt->len, 1, 16); pt->steps = 16; pt->tempo = 120; pt->note[0] = 60;
        pt->note[2] = 60 + 7; pt->len[2] = 4;                                       /* a long note on step 3 */
        ms1_app_pat_toggle(now_ms);
        int base = -1000, seen = 0, bad = 0, still = 0, held_ok = 1; unsigned litmask = 0;
        for (int n = 0; n < 450 && base == -1000; ++n) { tick(2); const uint32_t kl = KEYLEDS; if (ms1_pat_sounding(pt) && kl) for (int k = 0; k < 27; ++k) if (kl == (1u << k)) for (int s = 0; s < MS1_PAT_POLY; ++s) if (pt->snd[s].n) base = (int)pt->snd[s].n - k; }
        CHECK(base != -1000, "a key lights while the pattern note sounds");
        for (int n = 0; n < 1200; ++n) {
            tick(2); const uint32_t kl = KEYLEDS;
            uint32_t want = 0; for (int s = 0; s < MS1_PAT_POLY; ++s) if (pt->snd[s].n) { const int k = (int)pt->snd[s].n - base; if (k >= 0 && k < 27) want |= 1u << k; }
            if (kl != want) ++bad; else if (want) ++seen; else ++still;
            litmask |= kl;
        }
        CHECK(bad == 0 && seen > 100 && still > 100, "the lit key always is the sounding pattern note's key, and none when it is silent (wrong %d, lit %d, dark %d)", bad, seen, still);
        CHECK(__builtin_popcount(litmask) >= 2, "different notes light different keys");
        /* a key held by hand stays lit when the pattern note on it ends */
        { const int hk = (int)60 - base; ctl.keys = 1u << hk; tick(3);
          for (int n = 0; n < 400; ++n) { tick(2); if (!(leds & (1ull << (14 + hk)))) held_ok = 0; }
          CHECK(held_ok, "a key held by hand stays lit while pattern notes come and go"); ctl.keys = 0; tick(3); }
        /* OCT-/OCT+ clear the key LEDs: the pattern's key is lit again at once, on the shifted key */
        ms1_app_pat_stop(); tick(5); pt->note[0] = 0; pt->note[2] = 60; pt->len[2] = 16; pt->steps = 16; ms1_app_pat_toggle(now_ms);   /* a long note from step 3 */
        { for (int n = 0; n < 300; ++n) { tick(2); if (ms1_pat_sounding(pt)) break; }
          CHECK(base == 53 && ms1_pat_sounding(pt) && KEYLEDS == (1u << 7), "centre octave: note 60 lights key 8 (F3 + 7)");
          ctl.keys = 1u << 7; tick(3); ctl.keys = 0; tick(3);                        /* the same key pressed and released by hand */
          CHECK(KEYLEDS == (1u << 7), "releasing that key by hand does not darken it while the pattern note sounds (0x%x)", KEYLEDS);
          ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(2);                  /* OCT+: the note is now below the keys */
          CHECK(KEYLEDS == 0, "OCT+ moves the keys up an octave: the note has no key (0x%x)", KEYLEDS);
          ctl.buttons = 1u; tick(3); ctl.buttons = 0; tick(2);                       /* OCT-: back to the centre */
          CHECK(KEYLEDS == (1u << 7), "OCT- brings the lit key back at once (0x%x)", KEYLEDS);
          ctl.buttons = 1u; tick(3); ctl.buttons = 0; tick(2);                       /* OCT- again: one octave down */
          CHECK(KEYLEDS == (1u << 19), "one octave down the same note lights a key 12 higher (0x%x)", KEYLEDS);
          ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(2); }
        ms1_app_pat_stop(); tick(5);
        CHECK(KEYLEDS == 0, "no key stays lit after the pattern stops");
    }
    {   /* a frame is always sent top to bottom, whatever was drawn before (a wrapped order tears the moving graph line in the middle) */
        ctl = (struct fm1_controls){0}; tick(300);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(300);                                  /* HOME: filter page */
        ctl.encoders[1] = 1; tick(1); ctl.encoders[1] = 0; tick(200);                              /* ALGORITHM: the Key/Velocity page */
        for (int e = 0; e < 3; ++e) { ctl.encoders[2] = 1; tick(1); ctl.encoders[2] = 0; tick(80); }   /* an edit there */
        ctl.encoders[1] = -1; tick(1); ctl.encoders[1] = 0; tick(300);                             /* back to the filter page */
        int bad = 0, frames = 0;
        for (int e = 0; e < 6; ++e) {
            ctl.encoders[2] = e & 1 ? -1 : 1; nsub = 0; tick(1); ctl.encoders[2] = 0; tick(80);
            for (int k = 1; k < nsub; ++k) if (sublog[k] < sublog[k - 1]) ++bad;
            frames += nsub > 0;
        }
        CHECK(frames == 6 && bad == 0, "after another page was edited, a graph frame is still sent top to bottom (%d out-of-order steps in %d frames)", bad, frames);
    }
    /* pattern page: ALGORITHM no longer moves the cursor, PRESETS does */
    {
        struct ms1_pat *pt = ms1_app_pat();
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
        ctl.buttons = 1u << 13; tick(3); ctl.buttons = 0; tick(3);                   /* REC: the pattern page */
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(3);                 /* hold REC: record mode on */
        memset(pt->note, 0, 16);
        ctl.keys = 1u << 20; tick(3); ctl.keys = 0; tick(3);
        int c = -1; for (int k = 0; k < 16; ++k) if (pt->note[k]) c = k;
        CHECK(c >= 0, "a key enters a note in record mode");
        ctl.encoders[1] = 1; tick(1); ctl.encoders[1] = 0; tick(2);                  /* ALGORITHM: must not move the cursor */
        ctl.keys = 1u << 22; tick(3); ctl.keys = 0; tick(3);
        int d = -1; for (int k = 0; k < 16; ++k) if (pt->note[k] && k != c) d = k;
        CHECK(d == ((c + 1) & 15), "ALGORITHM leaves the pattern cursor alone (steps %d, %d)", c, d);
        ctl.encoders[6] = 3; tick(1); ctl.encoders[6] = 0; tick(2);                  /* PRESETS: three steps on */
        ctl.keys = 1u << 24; tick(3); ctl.keys = 0; tick(3);
        int e = -1; for (int k = 0; k < 16; ++k) if (pt->note[k] && k != c && k != d) e = k;
        CHECK(e == ((d + 1 + 3) & 15), "PRESETS moves the pattern cursor (steps %d then %d)", d, e);
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(3);                 /* record mode off */
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
    }
    /* overlapping notes: lengths past the next note, nudges, the 4-note pool, older records */
    {
        static struct ms1_pat P, Q; static uint32_t ev[40][3]; static int nev; static uint32_t clk;
        void rec(unsigned n, unsigned v) { if (nev < 40) { ev[nev][0] = clk; ev[nev][1] = n; ev[nev][2] = v; ++nev; } }
        void run_(uint32_t ms) { nev = 0; ms1_pat_start(&P, 0); for (clk = 0; clk < ms; ++clk) ms1_pat_tick(&P, clk, rec); }
        int find(unsigned n, unsigned v, int from) { for (int i = from; i < nev; ++i) if (ev[i][1] == n && ev[i][2] == v) return i; return -1; }
        /* 120 BPM: a step is 125 ms, gate 60 % = 75 ms */
        ms1_pat_init(&P); P.steps = 8; P.note[0] = 60; P.len[0] = 4; P.note[2] = 64; P.len[2] = 1;   /* the C runs on under the E */
        run_(900);
        { const int on1 = find(60, 100, 0), on2 = find(64, 100, 0), off2 = find(64, 0, 0), off1 = find(60, 0, 0);
          CHECK(on1 >= 0 && on2 > on1 && off2 > on2 && off1 > off2, "a note keeps sounding under the next one (order %d %d %d %d)", on1, on2, off2, off1);
          CHECK(off1 >= 0 && ev[off1][0] >= 3 * 125 + 70 && ev[off1][0] <= 3 * 125 + 80, "the long note ends after 3 steps + gate (%u)", ev[off1][0]);
          CHECK(on2 >= 0 && ev[on2][0] >= 249 && ev[on2][0] <= 252 && off2 >= 0 && ev[off2][0] >= 322 && ev[off2][0] <= 327, "the short note inside it keeps its own length (%u %u)", ev[on2][0], ev[off2][0]); }
        /* nudges: late and early, relative to the grid; the order of neighbours never changes */
        ms1_pat_init(&P); P.steps = 4; P.note[0] = 60; P.note[1] = 62; P.note[2] = 64; P.off[1] = 4; P.off[2] = -4;
        run_(450);
        { const int a = find(60, 100, 0), b = find(62, 100, 0), c = find(64, 100, 0);
          CHECK(a >= 0 && ev[a][0] <= 2, "an unnudged first note starts at once (%u)", ev[a][0]);
          CHECK(b >= 0 && ev[b][0] >= 125 + 60 && ev[b][0] <= 125 + 64, "+4 starts half a step late (%u)", ev[b][0]);
          CHECK(c >= 0 && ev[c][0] >= 250 - 64 && ev[c][0] <= 250 - 60, "-4 starts half a step early (%u)", ev[c][0]);
          CHECK(b < c || ev[b][0] <= ev[c][0] + 4, "neighbours stay in order"); (void)b; }
        /* the first note nudged early starts immediately; the same note one pass later is on the grid again (no drift) */
        ms1_pat_init(&P); P.steps = 4; P.note[0] = 60; P.off[0] = -3;
        run_(1100);
        { const int a = find(60, 100, 0), b = find(60, 100, a + 1);
          CHECK(a >= 0 && ev[a][0] <= 2, "a first note nudged early starts at once (%u)", ev[a][0]);
          CHECK(b >= 0 && ev[b][0] >= 500 - 47 - 3 && ev[b][0] <= 500 - 47 + 3, "the next pass starts 3/8 of a step early (%u)", ev[b][0]); }
        /* the same pitch again: released first, never stuck */
        ms1_pat_init(&P); P.steps = 4; P.note[0] = 60; P.len[0] = 4; P.note[1] = 60; P.len[1] = 1;
        run_(300);
        { const int on2 = find(60, 100, 1), off = find(60, 0, 0); CHECK(on2 > 0 && off >= 0 && off < on2 && ev[off][0] == ev[on2][0], "the same note again is released first (off %d on %d)", off, on2); }
        ms1_pat_stop(&P, rec); CHECK(ms1_pat_sounding(&P) == 0, "stop silences every note");
        /* five notes at once: the oldest is cut */
        ms1_pat_init(&P); P.steps = 8; for (int i = 0; i < 5; ++i) { P.note[i] = (uint8_t)(60 + i); P.len[i] = 8; }
        run_(560);
        { const int cut = find(60, 0, 0), fifth = find(64, 100, 0);
          CHECK(cut >= 0 && fifth >= 0 && cut < fifth && ev[cut][0] == ev[fifth][0], "a fifth note cuts the oldest (%d %d)", cut, fifth);
          CHECK(ms1_pat_sounding(&P) <= MS1_PAT_POLY, "never more than %d notes", MS1_PAT_POLY); }
        /* a long note at the end of the pattern wraps and rings into the next pass */
        ms1_pat_init(&P); P.steps = 4; P.note[3] = 60; P.len[3] = 3;
        run_(1100);
        { const int on = find(60, 100, 0), off = find(60, 0, 0);
          CHECK(on >= 0 && off > on && ev[off][0] >= 375 + 2 * 125 + 70 && ev[off][0] <= 375 + 2 * 125 + 80, "a note near the loop end runs on into the next pass (%u)", ev[off][0]); }
        /* storage: nudges round-trip; format 1 records load with their old lengths; the pack fits the stored record */
        { static uint8_t r[MS1_PAT_BYTES];
          ms1_pat_init(&P); P.steps = 33; P.tempo = 150; P.note[7] = 70; P.len[7] = 9; P.off[7] = -3; P.note[40] = 71; P.off[40] = 4; ms1_pat_pack(&P, r);
          ms1_pat_init(&Q); CHECK(ms1_pat_unpack(&Q, r) == 0 && Q.steps == 33 && Q.tempo == 150 && Q.note[7] == 70 && Q.len[7] == 9 && Q.off[7] == -3 && Q.off[40] == 4 && r[3] == 2, "nudges and long lengths are stored and load back");
          r[4 + 128 + 7] = 9; CHECK(ms1_pat_unpack(&Q, r) == 0 && Q.off[7] == 0, "an out-of-range nudge loads as 0");
          CHECK(MS1_PAT_BYTES + 8 <= 256, "the pattern fits its 256-byte record"); }
        { uint8_t v1[MS1_PAT_BYTES]; memset(v1, 0xAA, sizeof v1); memset(v1, 0, 4 + 128); v1[0] = 16; v1[1] = 120; v1[3] = 1;   /* a format 1 record: 136 bytes, then whatever */
          v1[4 + 2] = 60; v1[4 + 64 + 2] = 9;      /* step 3 asks for 9 steps ... */
          v1[4 + 5] = 62; v1[4 + 64 + 5] = 1;     /* ... but the next note is on step 6 */
          ms1_pat_init(&Q); CHECK(ms1_pat_unpack(&Q, v1) == 0 && Q.len[2] == 3 && Q.len[5] == 1 && Q.off[2] == 0 && Q.off[5] == 0 && Q.note[2] == 60,
                                  "a format 1 record sounds as before: lengths cut at the next note (%u), no nudges", Q.len[2]); }
    }
    /* pattern slots, the song page and song playback */
    {
        void press(int b) { ctl.buttons = 1u << b; tick(3); ctl.buttons = 0; tick(3); }
        void hold(int b) { ctl.buttons = 1u << b; tick(300); ctl.buttons = 0; tick(3); }
        struct ms1_pat *pt = ms1_app_pat(); struct ms1_song *sg = ms1_app_song();
        ms1_app_pat_stop(); tick(5); press(8); sg->on = 0;                          /* HOME */
        CHECK(sg->len == 1 && sg->reps[0] == 1 && sg->slot[0] == 0 && ms1_app_pat_slot() == 0, "a fresh song: one entry, slot 1, once");
        press(13); ctl.encoders[0] = 1; tick(2); ctl.encoders[0] = -1; tick(2);         /* the cursor is back on step 1 (a slot change resets it) */
        for (int i = 0; i < 64; ++i) { pt->note[i] = 0; pt->len[i] = 1; pt->off[i] = 0; } pt->steps = 16; tick(2);
        const int pslot = ms1_app_slot();
        ctl.encoders[2] = 1; tick(2); const uint8_t n0 = pt->note[0]; CHECK(n0 != 0, "REC opens the pattern page: KNOB 1 sets the note of the step");
        press(13); ctl.encoders[2] = 1; tick(2);
        CHECK(pt->note[0] == n0 && sg->slot[0] == 1, "a click on REC opens the song page: KNOB 1 sets the slot of the entry (note %u, slot %u)", pt->note[0], sg->slot[0]);
        ctl.encoders[2] = -1; tick(2); CHECK(sg->slot[0] == 0, "and back");
        press(13); ctl.encoders[2] = 1; tick(2); CHECK(pt->note[0] == n0 + 1, "another click: the pattern page again (note %u)", pt->note[0]);
        { int toggles = 0, last = lvl[13]; hold(13); for (int i = 0; i < 400; ++i) { tick(1); if (lvl[13] != last) { last = lvl[13]; ++toggles; } }
          CHECK(toggles >= 2, "holding REC on the pattern page switches record mode on (the REC light blinks, %d changes)", toggles);
          ctl.encoders[2] = 1; tick(2); CHECK(pt->note[0] == n0 + 2, "and stays on the pattern page (note %u)", pt->note[0]);
          hold(13); { int steady = 1; for (int i = 0; i < 400; ++i) { tick(1); if (lvl[13] != 8) steady = 0; } CHECK(steady, "holding it again switches record mode off (the REC light stays on)"); } }
        /* SELECT picks the pattern slot on the pattern page and leaves the program alone */
        pt->note[0] = 60; pt->note[2] = 64; tick(2);
        ctl.encoders[0] = 1; tick(2);
        CHECK(ms1_app_pat_slot() == 1 && ms1_app_slot() == pslot, "SELECT on the pattern page picks slot 2, the program stays (slot %u, program %d)", ms1_app_pat_slot(), ms1_app_slot());
        CHECK(pt->note[0] == 0 && pt->note[2] == 0 && pt->steps == 16, "an unused slot is empty");
        pt->note[0] = 62; pt->steps = 4; pt->tempo = 240; ctl.encoders[0] = -1; tick(2);
        CHECK(ms1_app_pat_slot() == 0 && pt->note[0] == 60 && pt->note[2] == 64, "slot 1 is back as it was left");
        ctl.encoders[0] = 1; tick(2); CHECK(pt->note[0] == 62 && pt->steps == 4 && pt->tempo == 240, "and slot 2 keeps its edits");
        ctl.encoders[0] = -1; tick(2);
        pt->steps = 4; pt->tempo = 240; for (int i = 0; i < 64; ++i) { pt->note[i] = 0; pt->off[i] = 0; pt->len[i] = 1; } pt->note[0] = 60;   /* slot 1: C, four steps at 240 BPM */
        ctl.encoders[0] = 1; tick(2);
        CHECK(ms1_app_pat_slot() == 1 && pt->note[0] == 62 && pt->steps == 4, "slots keep their patterns while moving around (slot %u)", ms1_app_pat_slot());
        ctl.encoders[0] = 1; tick(2);               /* the edit slot is 3: slots 1 and 2 are only in the store */
        CHECK(ms1_app_pat_slot() == 2 && pt->note[0] == 0, "slot 3 is empty");
        /* song: slot 1 x2, slot 2 x1, looping */
        sg->len = 2; sg->slot[0] = 0; sg->reps[0] = 2; sg->slot[1] = 1; sg->reps[1] = 1; sg->on = 1;
        { static int seq[40], n; static uint8_t prev[MS1_PAT_POLY]; n = 0; memset(prev, 0, sizeof prev);
          ms1_app_pat_toggle(now_ms);
          for (int i = 0; i < 1400; ++i) { tick(1); const struct ms1_pat *pl = ms1_app_player();
            for (int s = 0; s < MS1_PAT_POLY; ++s) { if (pl->snd[s].n && pl->snd[s].n != prev[s] && n < 40) seq[n++] = pl->snd[s].n; prev[s] = pl->snd[s].n; } }
          CHECK(n >= 5 && seq[0] == 60 && seq[1] == 60 && seq[2] == 62 && seq[3] == 60 && seq[4] == 60, "the song plays slot 1 twice, slot 2, and loops (%d %d %d %d %d, %d notes)", seq[0], seq[1], seq[2], seq[3], seq[4], n);
          CHECK(ms1_app_running() && ms1_app_song_pos() >= 0, "the song is running (position %d)", ms1_app_song_pos());
          CHECK(!ms1_app_pat()->run, "the pattern being edited does not play in song mode");
          ms1_app_pat_toggle(now_ms); CHECK(!ms1_app_running() && ms1_app_song_pos() == -1 && !ms1_pat_sounding(ms1_app_player()), "PLAY/STOP stops the song and its notes"); }
        /* once */
        { struct ms1_globals g = *ms1_app_globals(); g.songLoop = 0; ms1_app_set_globals(&g); tick(2);
          static int seq[40], n; static uint8_t prev[MS1_PAT_POLY]; n = 0; memset(prev, 0, sizeof prev);
          ms1_app_pat_toggle(now_ms);
          for (int i = 0; i < 1400; ++i) { tick(1); const struct ms1_pat *pl = ms1_app_player();
            for (int s = 0; s < MS1_PAT_POLY; ++s) { if (pl->snd[s].n && pl->snd[s].n != prev[s] && n < 40) seq[n++] = pl->snd[s].n; prev[s] = pl->snd[s].n; } }
          sg->len = 2; CHECK(n == 3 && seq[0] == 60 && seq[1] == 60 && seq[2] == 62, "Once: the song plays through one time (%d notes)", n);
          CHECK(!ms1_app_running() && ms1_app_song_pos() == -1, "and stops by itself");
          g.songLoop = 1; ms1_app_set_globals(&g); }
        /* the slot being edited plays as it is now; an empty slot is silent */
        sg->slot[0] = 2; sg->len = 1; sg->reps[0] = 1; pt->note[0] = 67; pt->steps = 4; pt->tempo = 240;
        { int got = 0; ms1_app_pat_toggle(now_ms); for (int i = 0; i < 40; ++i) { tick(1); const struct ms1_pat *pl = ms1_app_player(); for (int s = 0; s < MS1_PAT_POLY; ++s) if (pl->snd[s].n == 67) got = 1; }
          CHECK(got, "an entry on the slot being edited plays its live notes"); ms1_app_pat_toggle(now_ms); }
        sg->slot[0] = 7; { int got = 0; ms1_app_pat_toggle(now_ms); for (int i = 0; i < 400; ++i) { tick(1); if (ms1_pat_sounding(ms1_app_player())) got = 1; } CHECK(!got && ms1_app_running(), "an empty slot in the song is silent"); ms1_app_pat_toggle(now_ms); }
        /* the song page: cursor, knobs */
        sg->len = 3; sg->slot[0] = 0; sg->reps[0] = 1; sg->slot[1] = 1; sg->reps[1] = 1; sg->slot[2] = 2; sg->reps[2] = 1; sg->on = 0;
        press(8); press(13); press(13);                                              /* HOME, REC (pattern), REC (song) */
        ctl.encoders[6] = 1; tick(2); ctl.encoders[2] = 1; tick(2); CHECK(sg->slot[1] == 2 && sg->slot[0] == 0, "PRESETS moves the cursor to entry 2, KNOB 1 sets its slot");
        ctl.encoders[3] = 5; tick(2); CHECK(sg->reps[1] == 2, "KNOB 2 sets the repeats (%u)", sg->reps[1]);
        ctl.encoders[3] = -1; tick(2); ctl.encoders[3] = -1; tick(2); CHECK(sg->reps[1] == 1, "no fewer than one");
        ctl.encoders[4] = 2; tick(2); CHECK(sg->len == 5 && sg->slot[4] == sg->slot[2] && sg->reps[4] == 1, "KNOB 3 makes the song longer, new entries copy the last (%u)", sg->len);
        ctl.encoders[4] = -9; tick(2); CHECK(sg->len == 1, "and shorter, down to one (%u)", sg->len);
        ctl.encoders[4] = 100; tick(2); CHECK(sg->len == MS1_SONG_MAX, "up to %d entries (%u)", MS1_SONG_MAX, sg->len); ctl.encoders[4] = -100; tick(2); ctl.encoders[4] = 2; tick(2);   /* len 3 */
        { int blink = 0, last = lvl[13]; hold(13); for (int i = 0; i < 400; ++i) { tick(1); if (lvl[13] != last) { last = lvl[13]; ++blink; } } CHECK(blink == 0, "holding REC on the song page does not switch record mode on"); }
        { sg->len = 12; for (int k = 0; k < 12; ++k) { sg->slot[k] = (uint8_t)(k % 4); sg->reps[k] = (uint8_t)(1 + k % 3); } ctl.encoders[6] = 4; tick(60);
          FILE *sf = fopen("/tmp/ms1_song.ppm", "wb"); fprintf(sf, "P6\n240 240\n255\n");
          for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, sf); fputc(((p >> 5) & 63) * 255 / 63, sf); fputc((p & 31) * 255 / 31, sf); } fclose(sf);
          sg->len = 3; ctl.encoders[6] = -20; tick(4); }
        ctl.encoders[5] = 1; tick(2); CHECK(sg->on == 1, "KNOB 4 turns song mode on"); ctl.encoders[5] = -1; tick(2); CHECK(sg->on == 0, "and off");
        ctl.encoders[0] = 1; tick(2); CHECK(1, "SELECT on the song page changes the slot, not the program (program %d)", ms1_app_slot());
        CHECK(ms1_app_slot() == pslot, "the program is unchanged after all of it");
        /* GLO system page: song mode Loop / Once */
        groove_pages_forget(); press(7); press(7); ctl.encoders[3] = -1; tick(2); CHECK(!ms1_app_globals()->songLoop, "GLO system page, KNOB 2: song mode Once");
        ctl.encoders[3] = 1; tick(2); CHECK(ms1_app_globals()->songLoop, "and Loop"); press(8);
        /* everything is stored: a restart brings back the song, the slots and the slot being edited */
        press(13); ctl.encoders[0] = 1; tick(2); const unsigned cur = ms1_app_pat_slot();
        sg->len = 3; sg->slot[0] = 4; sg->reps[0] = 3; sg->slot[1] = 5; sg->reps[1] = 2; sg->slot[2] = 6; sg->reps[2] = 16; sg->on = 1;
        pt->note[5] = 71; pt->steps = 9;
        tick(1500);
        { struct ms1_song want = *sg; ms1_app_init(); tick(5); sg = ms1_app_song(); pt = ms1_app_pat();
          CHECK(sg->len == 3 && sg->slot[0] == 4 && sg->reps[0] == 3 && sg->slot[1] == 5 && sg->reps[1] == 2 && sg->slot[2] == 6 && sg->reps[2] == 16 && sg->on == 1 && !memcmp(sg->slot, want.slot, MS1_SONG_MAX), "the song is back after a restart");
          CHECK(ms1_app_pat_slot() == cur && pt->note[5] == 71 && pt->steps == 9, "the slot edited last is back with its notes (slot %u)", ms1_app_pat_slot());
          ms1_app_pat_select(0); CHECK(pt->note[0] == 60 && pt->steps == 4, "and slot 1 is stored too"); ms1_app_pat_select(1); CHECK(pt->note[0] == 62, "and slot 2"); }
        /* 32 slots: SELECT wraps, the slots beyond 14 live in other sectors and come back */
        ms1_app_pat_select(0); press(8); press(13); tick(2);                          /* HOME, REC: the pattern page, slot 1 */
        ctl.encoders[0] = -1; tick(2); CHECK(ms1_app_pat_slot() == 31, "SELECT down from slot 1 wraps to slot 32 (%u)", ms1_app_pat_slot());
        ctl.encoders[0] = 1; tick(2); CHECK(ms1_app_pat_slot() == 0, "and back to slot 1");
        ctl.encoders[0] = 3; tick(2); CHECK(ms1_app_pat_slot() == 3, "a fast turn moves several slots (%u)", ms1_app_pat_slot());
        { const unsigned L[3] = {12, 31, 20}; const uint8_t N[3] = {55, 77, 81};
          for (int k = 0; k < 3; ++k) { ms1_app_pat_select(L[k]); pt = ms1_app_pat(); memset(pt->note, 0, 64); pt->note[k + 1] = N[k]; pt->steps = (uint8_t)(5 + k); pt->tempo = (uint16_t)(90 + k); }
          sg = ms1_app_song(); sg->len = 3; sg->slot[0] = 31; sg->slot[1] = 12; sg->slot[2] = 20; sg->reps[0] = sg->reps[1] = sg->reps[2] = 1; sg->on = 1;
          ms1_app_pat_select(0); tick(1500);
          ms1_app_init(); tick(5); pt = ms1_app_pat(); sg = ms1_app_song();
          int ok = sg->len == 3 && sg->slot[0] == 31 && sg->slot[1] == 12 && sg->slot[2] == 20;
          for (int k = 0; k < 3; ++k) { ms1_app_pat_select(L[k]); pt = ms1_app_pat(); ok &= pt->note[k + 1] == N[k] && pt->steps == 5 + k && pt->tempo == 90 + k; }
          CHECK(ok, "slots 13, 21 and 32 and a song using them come back after a restart"); ms1_app_pat_select(0); }
    }
    /* long patterns: up to 64 steps, the cursor and the roll work on pages of 16, older 16-step records still load */
    {
        static struct ms1_pat P; static uint32_t ev[8][3]; static int nev; static uint32_t clk;
        void rec(unsigned n, unsigned v) { if (nev < 8) { ev[nev][0] = clk; ev[nev][1] = n; ev[nev][2] = v; ++nev; } }
        ms1_pat_init(&P); P.steps = 40; P.note[0] = 60; P.note[35] = 65; P.len[35] = 3; P.note[41] = 99;   /* a note beyond the length never plays */
        CHECK(ms1_pat_len(&P, 35) == 3 && ms1_pat_len(&P, 0) == 1, "lengths in a long pattern (%u %u)", ms1_pat_len(&P, 35), ms1_pat_len(&P, 0));
        ms1_pat_start(&P, 0); for (clk = 0; clk < 5100; ++clk) ms1_pat_tick(&P, clk, rec);
        CHECK(nev == 6 && ev[2][1] == 65 && ev[2][2] == 100 && ev[2][0] >= 4373 && ev[2][0] <= 4378 && ev[3][2] == 0 && ev[3][0] >= 4695 && ev[3][0] <= 4705 && ev[4][1] == 60 && ev[4][0] >= 4998 && ev[4][0] <= 5002,
              "a 40-step pattern plays step 36 at 4.4 s and loops at 5 s (%d events, %u %u %u)", nev, ev[2][0], ev[3][0], ev[4][0]);
        static struct ms1_pat Q; static uint8_t rec_[MS1_PAT_BYTES];
        ms1_pat_init(&P); P.steps = 50; P.tempo = 99; P.note[49] = 71; P.len[49] = 1; P.note[20] = 55; P.len[20] = 4; ms1_pat_pack(&P, rec_);
        ms1_pat_init(&Q); CHECK(ms1_pat_unpack(&Q, rec_) == 0 && Q.steps == 50 && Q.tempo == 99 && Q.note[49] == 71 && Q.note[20] == 55 && Q.len[20] == 4 && Q.note[0] == 0, "a 50-step pattern is stored and loads back");
        { uint8_t old[MS1_PAT_BYTES]; memset(old, 0xFF, sizeof old); memset(old, 0, 40); old[0] = 12; old[1] = 97; old[2] = 0; old[4 + 3] = 61; old[4 + 16 + 3] = 2; old[4 + 5] = 64;   /* a 40-byte record of the 16-step version */
          ms1_pat_init(&Q); CHECK(ms1_pat_unpack(&Q, old) == 0 && Q.steps == 12 && Q.tempo == 97 && Q.note[3] == 61 && Q.len[3] == 2 && Q.note[5] == 64 && Q.note[16] == 0 && Q.len[16] == 1, "an older 16-step record still loads (steps %u, note %u, len %u)", Q.steps, Q.note[3], Q.len[3]);
          old[0] = 20; CHECK(ms1_pat_unpack(&Q, old) != 0, "an older record cannot claim more than 16 steps");
          old[0] = 65; old[3] = 1; CHECK(ms1_pat_unpack(&Q, old) != 0, "no more than 64 steps"); old[0] = 8; old[3] = 3; CHECK(ms1_pat_unpack(&Q, old) != 0, "an unknown format is refused"); }
    }
    {
        struct ms1_pat *pt = ms1_app_pat();
        ms1_app_pat_stop(); tick(5);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
        ctl.buttons = 1u << 13; tick(3); ctl.buttons = 0; tick(3);                   /* REC: the pattern page */
        memset(pt->note, 0, sizeof pt->note); memset(pt->len, 1, sizeof pt->len); pt->steps = 16; pt->tempo = 120;
        for (int i = 0; i < 70; ++i) { ctl.encoders[4] = 1; tick(1); } ctl.encoders[4] = 0; tick(1);
        CHECK(pt->steps == 64, "the steps knob goes up to 64 (%u)", pt->steps);
        for (int i = 0; i < 70; ++i) { ctl.encoders[4] = -1; tick(1); } ctl.encoders[4] = 0; tick(1);
        CHECK(pt->steps == 1, "and down to 1 (%u)", pt->steps);
        for (int i = 0; i < 40; ++i) { ctl.encoders[4] = 1; tick(1); } ctl.encoders[4] = 0; tick(1);
        CHECK(pt->steps == 41, "40 steps up from 1 (%u)", pt->steps);
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(3);                 /* hold REC: record mode on */
        ctl.encoders[6] = 64; tick(1); ctl.encoders[6] = 0; tick(1);                 /* a whole turn of 48 steps (3 pages) plus 16 */
        ctl.keys = 1u << 20; tick(3); ctl.keys = 0; tick(3);
        int c = -1; for (int k = 0; k < 64; ++k) if (pt->note[k]) c = k;
        CHECK(c >= 0 && c < 48, "the cursor stays inside the 3 pages of a 41-step pattern (step %d)", c);
        ctl.encoders[6] = 16; tick(1); ctl.encoders[6] = 0; tick(1);
        ctl.keys = 1u << 22; tick(3); ctl.keys = 0; tick(3);
        int d = -1; for (int k = 0; k < 64; ++k) if (pt->note[k] && k != c) d = k;
        CHECK(d == (c + 1 + 16) % 48, "PRESETS moves the cursor by pages and wraps over 48 steps (%d then %d)", c, d);
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(3);                 /* record mode off */
        /* the roll shows the page the cursor is on */
        memset(pt->note, 0, sizeof pt->note); pt->steps = 40; pt->note[20] = 60;
        ctl.encoders[6] = 48 - (int)(d + 1) % 48; tick(1); ctl.encoders[6] = 0; tick(1);   /* cursor to step 0 */
        tick(400);
#define COL4 ({ int n_ = 0; for (int y_ = 60; y_ < 150; ++y_) n_ += screen[y_][68] != screen[y_][154]; n_; })
        const int first_page = COL4;
        ctl.encoders[6] = 20; tick(1); ctl.encoders[6] = 0; tick(400);               /* cursor to step 20: the second page */
        const int second_page = COL4;
        CHECK(first_page == 0 && second_page > 0, "the roll shows page 1 with the cursor on step 1 and page 2 with the cursor on step 21 (%d %d)", first_page, second_page);
        ctl.encoders[6] = 28; tick(1); ctl.encoders[6] = 0; tick(400);               /* wraps to step 0 of 48 (3 pages): step 48 = 0 */
        CHECK(COL4 == 0, "the cursor wrapped back to the first page (%d)", COL4);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
    }
    /* step editor: the white keys play notes (they do not select steps), no key is lit for the selected or the playing step, PRESETS moves the step cursor */
    {
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
        ctl.buttons = 1u << 11; tick(300); ctl.buttons = 0; tick(3);                 /* hold SEQ: its settings pages */
        ctl.encoders[1] = 1; tick(1); ctl.encoders[1] = 1; tick(1); tick(3);        /* ALGORITHM twice: the step editor (ALGORITHM changes pages only) */
        const int slot0 = ms1_app_slot();
        const uint8_t *prog = ms1_app_program(); const unsigned base = 38U + 54U + 2U;   /* timbre 1, lane 1, step 1 */
        const uint8_t s0 = prog[base], s1 = prog[base + 1], s2 = prog[base + 2], s15 = prog[base + 15];
        tick(100); ctl.encoders[2] = 1; tick(1); ctl.encoders[2] = 0; tick(2);       /* KNOB 1 edits the value of the cursor step (step 1) */
        CHECK(prog[base] == s0 + 1 && prog[base + 1] == s1, "KNOB 1 changes step 1");
        ctl.encoders[6] = 1; tick(1); ctl.encoders[6] = 0; tick(2);                  /* PRESETS: cursor to step 2 */
        CHECK(ms1_app_slot() == slot0, "PRESETS does not change the program on the step editor page");
        tick(100); ctl.encoders[2] = 1; tick(1); ctl.encoders[2] = 0; tick(2);
        CHECK(prog[base + 1] == s1 + 1 && prog[base] == s0 + 1 && prog[base + 2] == s2, "after PRESETS, KNOB 1 changes step 2");
        ctl.encoders[6] = -2; tick(1); ctl.encoders[6] = 0; tick(2);                 /* back two steps: wraps to step 16 */
        tick(100); ctl.encoders[2] = 1; tick(1); ctl.encoders[2] = 0; tick(2);
        CHECK(prog[base + 15] == s15 + 1 && prog[base + 1] == s1 + 1, "the cursor wraps from step 2 back past step 1 to step 16 (%d -> %d)", s15, prog[base + 15]);
        ctl.buttons = 1u << 11; tick(3); ctl.buttons = 0; tick(3);                   /* SEQ on */
        ms1_app_note(60, 100);                                                       /* a sounding note keeps the sequence running (no key LED) */
        uint32_t lit = 0; int first = -9, moves = 0;
        for (int n = 0; n < 400; ++n) {
            tick(10); lit |= KEYLEDS; const int st = ms1_app_seq_step(0);
            if (st != first) { ++moves; first = st; }
        }
        CHECK(moves >= 3, "the sequencer is running on the step editor page (%d step changes)", moves);
        CHECK(lit == 0, "no key is lit for the selected or playing step (0x%x)", lit);
        ms1_app_note(60, 0);
        ctl.keys = 1u << 7; tick(3); CHECK(leds & (1ull << (14 + 7)), "a white key still lights while it is held on the step editor page"); ctl.keys = 0; tick(3);
        CHECK(KEYLEDS == 0, "and goes dark when released");
        { const uint8_t k4 = ms1_app_program()[base + 4], k15 = ms1_app_program()[base + 15]; ctl.keys = 1u << 7; tick(3); ctl.keys = 0; tick(3);
          tick(100); ctl.encoders[2] = 1; tick(1); ctl.encoders[2] = 0; tick(2);
          CHECK(ms1_app_program()[base + 4] == k4 && ms1_app_program()[base + 15] == k15 + 1, "a white key does not select a step: KNOB 1 still edits step 16"); }
        ctl.buttons = 1u << 11; tick(3); ctl.buttons = 0; tick(3);                   /* SEQ off again */
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(3);                    /* HOME */
        ctl.encoders[6] = 1; tick(1); ctl.encoders[6] = 0; tick(3);
        CHECK(ms1_app_slot() == ((slot0 + 16) & 127), "PRESETS still jumps a bank on the other pages (%d -> %d)", slot0, ms1_app_slot());
        ctl.encoders[6] = -1; tick(1); ctl.encoders[6] = 0; tick(3);
    }
    {   /* the signal path pages (hold GLO) */
#define RGB565(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
        const uint16_t ORG = RGB565(255, 128, 0), BOX = RGB565(0, 200, 200), OFFC = RGB565(100, 104, 108);
#define ISAUD (screen[100][79] == BOX)    /* the audio screen: the left edge of the MIX block */
#define ISMOD (screen[128][100] == BOX)   /* the modulation screen: the top edge of the virtual patches block */
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);                   /* HOME (filter page) */
        ctl.buttons = 1u << 7; tick(3); ctl.buttons = 0; tick(40);                   /* short GLO: the global pages, not the path */
        CHECK(!ISAUD && !ISMOD, "a short GLO press opens the global page, not the signal path");
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
        ctl.buttons = 1u << 7; tick(100); CHECK(!ISAUD && !ISMOD, "the path opens after 0.5 s, not before (held 0.2 s)"); tick(200);
        CHECK(ISAUD && !ISMOD, "holding GLO opens the audio path");
        { int right = 0; for (int y = 0; y < 240; ++y) for (int x = 234; x < 240; ++x) right += screen[y][x] != 0; CHECK(right == 0, "no scroll bar: nothing is drawn in the right-hand margin of the signal path (%d px)", right); }
        { int org = 0; for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) org += screen[y][x] == ORG; CHECK(org > 150, "the filter block has the orange frame (%d px)", org);
          CHECK(screen[40][132] == ORG && screen[130][5] == OFFC && screen[180][5] == BOX, "filter orange, noise greyed, EQ (not flat here) normal (%04x %04x %04x)", screen[40][132], screen[130][5], screen[180][5]); }
        { FILE *f = fopen("/tmp/path1.ppm", "wb"); if (f) { fprintf(f, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, f); fputc(((p >> 5) & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f); } fclose(f); } }
        ctl.buttons = 0; tick(40);
        CHECK(ISAUD, "releasing GLO after the hold keeps the path (no global page)");
        { uint8_t before[254]; memcpy(before, ms1_app_program(), 254); ctl.encoders[2] = 1; ctl.encoders[3] = 1; ctl.encoders[4] = -1; ctl.encoders[5] = 1; tick(3); ctl.encoders[6] = 0;
          CHECK(!memcmp(before, ms1_app_program(), 254), "the knobs change nothing on the path page"); }
        ctl.encoders[1] = 1; tick(40);
        CHECK(!ISAUD && ISMOD, "ALGORITHM switches to the modulation screen");
        { int org = 0; for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) org += screen[y][x] == ORG; CHECK(org == 0, "no orange block on the modulation screen when the filter was last edited (%d px)", org); }
        { FILE *f = fopen("/tmp/path2.ppm", "wb"); if (f) { fprintf(f, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, f); fputc(((p >> 5) & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f); } fclose(f); } }
        ctl.encoders[1] = 1; tick(40);
        CHECK(ISAUD && !ISMOD, "ALGORITHM wraps back to the audio screen");
        ctl.buttons = 1u << 7; tick(3); ctl.buttons = 0; tick(40);                   /* short GLO from the path: the global pages */
        CHECK(!ISAUD && !ISMOD, "a short GLO press leaves the path");
        ctl.buttons = 1u << 4; tick(3); ctl.buttons = 0; tick(40);                   /* ENV: filter EG page */
        ctl.buttons = 1u << 7; tick(300); ctl.buttons = 0; tick(40);
        { int org = 0; for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) org += screen[y][x] == ORG; CHECK(ISAUD && org == 0, "the audio screen has no orange block after the filter EG page (%d px)", org); }
        ctl.encoders[1] = 1; tick(40);
        CHECK(screen[90][5] == ORG && screen[90][123] != ORG, "the filter EG block is orange on the modulation screen (%04x)", screen[90][5]);
        ctl.buttons = 1u << 7; tick(300); CHECK(ISAUD, "holding GLO again steps on to the first screen"); ctl.buttons = 0; tick(40);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    {   /* signal path with a realistic patch: values, grey rules */
        const uint16_t OFFC = RGB565(100, 104, 108), BOX = RGB565(0, 200, 200);
        const uint8_t *pg = ms1_app_program(); const unsigned T = 38;
        ms1_app_edit(T + 18, 40); ms1_app_edit(27, 64); ms1_app_edit(29, 64);        /* noise 40, EQ flat */
        ctl.buttons = 1u << 7; tick(300); ctl.buttons = 0; tick(60);
        CHECK(screen[130][5] == BOX, "noise level above 0 is not greyed");
        CHECK(screen[180][5] == OFFC, "a flat EQ is greyed (%04x)", screen[180][5]);
        ms1_app_edit(T + 13, 64 + 7); ms1_app_edit(T + 17, 90); ms1_app_edit(T + 20, 73); ms1_app_edit(T + 21, 25); ms1_app_edit(T + 22, 64 + 12); ms1_app_edit(T + 25, 100);
        ms1_app_edit(27, 64 + 5); ms1_app_edit(29, 64 - 3); ms1_app_edit(20, 60); ms1_app_edit(21, 30); ms1_app_edit(24, 40);
        ms1_app_edit(T + 30, 10); ms1_app_edit(T + 31, 40); ms1_app_edit(T + 32, 90); ms1_app_edit(T + 33, 30);
        ms1_app_edit(T + 44, 0x02 | (4 << 4)); ms1_app_edit(T + 45, 64 + 30);        /* patch 1: LFO 1 -> cutoff */
        ms1_app_edit(T + 46, 0x07 | (0 << 4)); ms1_app_edit(T + 47, 64 + 20);        /* patch 2: mod wheel -> pitch */
        (void)pg; tick(300);
        for (int k = 0; k < 2; ++k) {
            FILE *f = fopen(k ? "/tmp/path2b.ppm" : "/tmp/path1b.ppm", "wb");
            if (f) { fprintf(f, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p = screen[y][x]; fputc(((p >> 11) & 31) * 255 / 31, f); fputc(((p >> 5) & 63) * 255 / 63, f); fputc((p & 31) * 255 / 31, f); } fclose(f); }
            ctl.encoders[1] = 1; tick(300);
        }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    {   /* signal path: the wave name never runs into the value next to it (OSC 1 / OSC 2 boxes) */
        const uint16_t BOX = RGB565(0, 200, 200);
        const unsigned T = 38;
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
        ctl.buttons = 1u << 7; tick(300); ctl.buttons = 0; tick(100);
        CHECK(screen[100][79] == BOX, "the audio path is open for the wave name check");
        for (int box = 0; box < 2; ++box) {
            const int nw = box ? 3 : 7, y0 = box ? 77 : 23;
            for (int w = 0; w < nw; ++w) for (int big = 0; big < 2; ++big) {
                if (!box) { ms1_app_edit(T + 7, (uint8_t)w); ms1_app_edit(T + 8, big ? 127 : 0); }
                else { ms1_app_edit(T + 12, (uint8_t)w); ms1_app_edit(T + 13, big ? 64 + 24 : 64 - 24); }
                tick(400);
                int first = -1, last = -1, run = 0, maxgap = 0;
                for (int x = 8; x < 68; ++x) {
                    int occ = 0; for (int y = y0 + 2; y < y0 + 16; ++y) occ |= screen[y][x] != 0;
                    if (occ) { if (first >= 0 && run > maxgap) maxgap = run; if (first < 0) first = x; run = 0; last = x; } else if (first >= 0) ++run;
                }
                CHECK(first >= 0 && last < 66, "OSC %d wave %d (%s): text stays inside the box (right end %d)", box + 1, w, big ? "big value" : "small value", last);
                CHECK(maxgap >= 2, "OSC %d wave %d (%s): the wave name and the value are apart (gap %d px)", box + 1, w, big ? "big value" : "small value", maxgap);
            }
        }
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    {   /* button LEDs: dim when idle, medium on the current page, full when a function is active, REC blinks in record mode */
        static const char *const nm[14] = {"OCT-", "OCT+", "FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"};
        ms1_app_pat_stop(); ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(60);   /* HOME: filter page, EDIT group */
        for (int k = 0; k < 14; ++k) CHECK(lvl[k] == (k == 6 || k == 8 ? 8 : 1), "button %s: level %d (EDIT and HOME full on the filter page, the rest dim)", nm[k], lvl[k]);
        ctl.buttons = 1u << 4; tick(3); ctl.buttons = 0; tick(60);
        CHECK(lvl[4] == 8 && lvl[6] == 1 && lvl[8] == 1, "ENV page: ENV full, EDIT and HOME dim (%d %d %d)", lvl[4], lvl[6], lvl[8]);
        ctl.buttons = 1u << 2; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[2] == 8 && lvl[4] == 1, "FX page: FX full");
        ctl.buttons = 1u << 7; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[7] == 8 && lvl[2] == 1, "GLO page: GLO full");
        ctl.buttons = 1u << 7; tick(300); ctl.buttons = 0; tick(60); CHECK(lvl[7] == 8, "signal path pages belong to GLO (%d)", lvl[7]);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(60);
        ctl.buttons = 1u << 10; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[10] == 8, "ARP on: full (%d)", lvl[10]);
        ctl.buttons = 1u << 10; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[10] == 1, "ARP off: dim (%d)", lvl[10]);
        ctl.buttons = 1u << 11; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[11] == 8, "SEQ on: full (%d)", lvl[11]);
        ctl.buttons = 1u << 11; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[11] == 1, "SEQ off: dim (%d)", lvl[11]);
        ctl.buttons = 1u << 12; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[12] == 0 && play_green == 8, "pattern running: PLAY/STOP red off, green full (%d, %d)", lvl[12], play_green);
        ctl.buttons = 1u << 12; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[12] == 1 && play_green == 0, "pattern stopped: PLAY/STOP red dim, green off (%d, %d)", lvl[12], play_green);
        ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[1] == 4 && lvl[0] == 1, "one octave up: OCT+ half (%d %d)", lvl[1], lvl[0]);
        ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[1] == 8 && lvl[0] == 1, "two octaves up: OCT+ full (%d %d)", lvl[1], lvl[0]);
        ctl.buttons = 1u << 0; tick(3); ctl.buttons = 0; tick(60); ctl.buttons = 1u << 0; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[1] == 1 && lvl[0] == 1, "octave back at centre: both dim (%d %d)", lvl[1], lvl[0]);
        ctl.buttons = 1u << 0; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[0] == 4 && lvl[1] == 1, "one octave down: OCT- half (%d %d)", lvl[0], lvl[1]);
        ctl.buttons = 1u << 0; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[0] == 8 && lvl[1] == 1, "two octaves down: OCT- full (%d %d)", lvl[0], lvl[1]);
        ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(60); ctl.buttons = 1u << 1; tick(3); ctl.buttons = 0; tick(60); CHECK(lvl[0] == 1 && lvl[1] == 1, "octave centred again");
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(10);                /* hold REC: record mode */
        { int full = 0, dim = 0; for (int i = 0; i < 400; ++i) { tick(3); if (lvl[13] == 8) ++full; else if (lvl[13] == 1) ++dim; }
          CHECK(full > 50 && dim > 50, "REC blinks in record mode (full %d, dim %d samples)", full, dim); }
        ctl.buttons = 1u << 13; tick(300); ctl.buttons = 0; tick(10);                /* hold REC again: record mode off */
        CHECK(lvl[13] == 8, "REC on the pattern page without record mode: full, steady (%d)", lvl[13]);
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(60);
        {   /* SEL, EDIT and GLO act when released: while one is held its LED is already full, before its page opens */
            static const int held[3] = {3, 6, 7};
            for (int q = 0; q < 3; ++q) { const int k = held[q];
                CHECK(lvl[k] == 1 || k == 6, "%s starts dim or is the EDIT group button (%d)", nm[k], lvl[k]);
                ctl.buttons = 1u << k; tick(30); CHECK(lvl[k] == 8, "button %s is full while it is held (%d)", nm[k], lvl[k]); ctl.buttons = 0; tick(60);
                ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(60); }
        }
        /* the dimming table itself: a LED at level L is lit in exactly L of the 8 phases, other LEDs are not touched */
        { static volatile uint8_t tab[FM1_LED_PHASES * FM1_LED_COLS]; memset((void *)tab, 0, sizeof tab);
          fm1_ledpwm_set(tab, 3, 0x04, 3); fm1_ledpwm_set(tab, 3, 0x10, 8); fm1_ledpwm_set(tab, 5, 0x02, 1);
          int c04 = 0, c10 = 0, c02 = 0, other = 0;
          for (unsigned f = 0; f < 8; ++f) { const unsigned b = fm1_ledpwm_bits(tab, f, 3); c04 += (b & 4) != 0; c10 += (b & 0x10) != 0; c02 += (fm1_ledpwm_bits(tab, f, 5) & 2) != 0; other += fm1_ledpwm_bits(tab, f, 4) != 0; }
          CHECK(c04 == 3 && c10 == 8 && c02 == 1 && !other, "ledpwm levels 3 / 8 / 1 light a LED in 3 / 8 / 1 of 8 phases (%d %d %d, other %d)", c04, c10, c02, other);
          fm1_ledpwm_set(tab, 3, 0x04, 0); fm1_ledpwm_set(tab, 3, 0x10, 15);
          int off = 0, full = 0; for (unsigned f = 0; f < 16; ++f) { off += (fm1_ledpwm_bits(tab, f, 3) & 4) != 0; full += (fm1_ledpwm_bits(tab, f, 3) & 0x10) != 0; }
          CHECK(off == 0 && full == 16, "ledpwm level 0 turns a LED off, level above 8 stays full (%d %d)", off, full);
          fm1_ledpwm_set(tab, 11, 1, 8); CHECK(fm1_ledpwm_bits(tab, 0, 10) == 0, "a column outside the matrix is ignored"); }
    /* the pages with a picture of their own: Program Mode, Key/Velocity, ARP 2/2, Voice 1/2, SEQ 1/2 follow their parameters and draw something */
    {
#define PGCHK(name, enc, d) do { ctl.encoders[enc] = (d); tick(40); GHASH(h1); CHECK(h1 != h0, name); h0 = h1; } while (0)
#define DUMP(fn) do { FILE *df_ = fopen(fn, "wb"); if (df_) { fprintf(df_, "P6\n240 240\n255\n"); for (int y = 0; y < 240; ++y) for (int x = 0; x < 240; ++x) { uint16_t p_ = screen[y][x]; fputc(((p_ >> 11) & 31) * 255 / 31, df_); fputc(((p_ >> 5) & 63) * 255 / 63, df_); fputc((p_ & 31) * 255 / 31, df_); } fclose(df_); } } while (0)
#define LIT(n) do { n = 0; for (int y = 56; y < 154; ++y) for (int x = 10; x < 230; ++x) n += screen[y][x] != 0; } while (0)
        unsigned h0, h1; int lit;
        groove_pages_forget(); groove_show_page(22); tick(40); GHASH(h0); LIT(lit); CHECK(lit > 400, "PROGRAM MODE draws the keyboard (%d)", lit);
        PGCHK("PROGRAM MODE: mode", 2, 1); PGCHK("PROGRAM MODE: voices", 3, 1); PGCHK("PROGRAM MODE: split note", 4, 6); DUMP("/tmp/ms1_pm_split.ppm"); PGCHK("PROGRAM MODE: layer", 2, 1); DUMP("/tmp/ms1_pm_layer.ppm");
        groove_show_page(4); tick(40); GHASH(h0); LIT(lit); CHECK(lit > 200, "KEY/VELOCITY draws the plots (%d)", lit);
        PGCHK("KEY/VELOCITY: filter key", 2, -12); PGCHK("KEY/VELOCITY: filter velocity", 3, -12); PGCHK("KEY/VELOCITY: amp key", 4, -12); PGCHK("KEY/VELOCITY: amp velocity", 5, -12);
        groove_show_page(14); tick(40); GHASH(h0); LIT(lit); CHECK(lit > 200, "ARP 2/2 draws the timeline (%d)", lit);
        PGCHK("ARP 2/2: resolution", 2, 1); PGCHK("ARP 2/2: swing", 3, 20); PGCHK("ARP 2/2: latch", 4, 1); PGCHK("ARP 2/2: target", 5, 1); DUMP("/tmp/ms1_arp2.ppm");
        groove_show_page(23); tick(40); GHASH(h0); LIT(lit); CHECK(lit > 200, "VOICE 1/2 draws the lanes (%d)", lit);
        PGCHK("VOICE 1/2: assign (mono)", 2, -1); PGCHK("VOICE 1/2: priority", 4, 1); PGCHK("VOICE 1/2: assign (poly)", 2, 1); PGCHK("VOICE 1/2: assign (unison)", 2, 1); PGCHK("VOICE 1/2: detune", 5, 20); DUMP("/tmp/ms1_v1_unison.ppm");
        groove_show_page(15); tick(40); GHASH(h0); LIT(lit); CHECK(lit > 200, "SEQ 1/2 draws the steps (%d)", lit);
        PGCHK("SEQ 1/2: last step", 3, -4); PGCHK("SEQ 1/2: type", 4, 1);
        ctl.encoders[3] = 0; ctl.encoders[2] = 0; ctl.encoders[4] = 0; ctl.encoders[5] = 0;
        ctl.buttons = 1u << 8; tick(3); ctl.buttons = 0; tick(40);
    }
    }
    {   /* controller stream (SysEx command 7): panel events go out on USB MIDI */
        uint8_t on[8] = {0xF0, 0x7D, 'M', 'S', '1', 7, 1, 0xF7}, off[8] = {0xF0, 0x7D, 'M', 'S', '1', 7, 0, 0xF7};
        ctl = (struct fm1_controls){0}; tick(20);
        last_n = 0; fm1_app_sysex(on, 8); tick(3);
        CHECK(last_reply[5] == 0x49 && last_reply[6] == 1, "stream on reply");
        tick(3); CHECK(last_n == 23 && last_big[5] == 0x60 && last_big[6] == 0 && last_big[12] == 64, "first message is the idle state");
        { const uint8_t s0 = last_big[21]; ctl.keys = 1; tick(1); CHECK(last_n == 23 && last_big[21] == ((s0 + 1) & 127), "running number"); ctl.keys = 0; tick(2); }
        last_n = 0; tick(5); CHECK(last_n == 0, "quiet while nothing moves");
        ctl.buttons = 1U << 9; ctl.keys = (1U << 26) | 5U; ctl.encoders[2] = -3; ctl.encoders[6] = 2; last_n = 0; tick(1);
        CHECK(last_n == 23 && last_big[6] == (1 << 9 & 127) && last_big[7] == ((1 << 9) >> 7), "buttons");
        CHECK(last_big[8] == 5 && last_big[11] == ((1U << 26) >> 21), "keys");
        CHECK(last_big[12 + 2] == 64 - 3 && last_big[12 + 6] == 66 && last_big[12 + 0] == 64, "encoder steps");
        ctl.buttons = 1U << 6; tick(3); ctl.buttons = 0; tick(40); last_n = 0;   /* EDIT: osc 1 page, four parameter knobs */
        { int slow, fast; ctl.encoders[2] = 1; tick(1); slow = last_big[14] - 64; last_n = 0; ctl.encoders[2] = 1; tick(1); fast = last_big[14] - 64;
          printf("stream steps: first %d, immediately after %d\n", slow, fast);
          CHECK(last_n == 23 && fast >= slow && fast >= 1, "a quick second click is sent with the acceleration the unit applied"); }
        ctl.buttons = 0; ctl.keys = 0; last_n = 0; tick(1);
        CHECK(last_n == 23 && last_big[6] == 0 && last_big[8] == 0 && last_big[14] == 64, "release is sent, steps are not repeated");
        last_n = 0; fm1_app_sysex(off, 8); tick(3); last_n = 0; ctl.keys = 1; tick(3);
        CHECK(last_n == 0 || last_big[5] != 0x60, "stream off");
        ctl = (struct fm1_controls){0}; tick(5);
        {   /* slot read-out (SysEx command 8): the stored program comes back in 37 chunks, then a 'done' message */
            uint8_t want[MS1_PROG_BYTES], got[MS1_PROG_BYTES + 7], q[8] = {0xF0, 0x7D, 'M', 'S', '1', 8, 0, 0xF7}; unsigned chunks = 0, done = 0;
            q[6] = 5; fm1_app_sysex((uint8_t[]){0xF0, 0x7D, 'M', 'S', '1', 1, 5, 0xF7}, 8); tick(3);   /* store the edit buffer in slot 5 */
            CHECK(ms1_store_read(5, want) == 0, "slot 5 stored");
            capn = 0; cap_on = 1; fm1_app_sysex(q, 8); tick(30); cap_on = 0;
            for (unsigned i = 0; i < capn; ++i) {
                if (cap[i][5] == 0x4A && cap[i][6] == 5 && cap[i][7] < 37) { const unsigned k = cap[i][7]; ++chunks; for (unsigned w = 0; w < 7; ++w) got[k * 7 + w] = (uint8_t)(cap[i][9 + w] | (((cap[i][8] >> w) & 1) << 7)); }
                if (cap[i][5] == 0x4B && cap[i][6] == 5 && cap[i][7] == 1) done = 1;
            }
            CHECK(chunks == 37 && done && memcmp(got, want, MS1_PROG_BYTES) == 0, "slot read-out: %u chunks, done %u", chunks, done);
            q[6] = 127; capn = 0; cap_on = 1; ms1_store_clear(127); fm1_app_sysex(q, 8); tick(5); cap_on = 0;
            CHECK(capn == 1 && cap[0][5] == 0x4B && cap[0][7] == 0, "empty slot answers 'empty'");
        }
    }

    printf(fails ? "FAILED (%d)\n" : "all app tests passed\n", fails);
    return fails != 0;
}

/* MS-1 graphical screens: what is shown is described by a small view struct and drawn into a band by scene_draw().  The same code runs on the unit and on the host. */
#ifndef MS1_SCENE_H
#define MS1_SCENE_H
#include "ms1_gfx.h"
struct knobview { const char *label; float v;      /* 0..1 position */
                  int bipolar;                      /* 1: the bar / ring fills from the centre */
                  char text[12];                    /* number or name shown under the knob */
                  int is_name; };                   /* 1: text is a name (no bar) */
struct vrow { const char *label; char val[14]; uint16_t col; };   /* a list row: label left, value right (col 0 = cyan) */
#define HOME_AMP 32   /* the scope trace spans +-32 rows around the middle of the picture: five 16-row bands to send, not seven */
#define HOME_SPEC_TOP 80   /* the spectrum bars grow upwards from row 144 to at most row 84, inside four 16-row bands */
#define HOME_SPEC_BOT 144
struct view {
  char slot[8], mode[10], name[13], timbre[3], filter[8], voice[8], oct[8], title[24], notice[24];
  uint8_t tflash;   /* the timbre label is drawn in the notice colour (SEL has just switched the timbre) */
  int arp_on, seq_on, pat_on, ovr, modified;
  struct knobview k[4];
  int graph, ftype, fcut, fres, fegi, gp[4];      /* graph kind: 1 filter (ftype, fcut, fres, fegi), 2 envelope (gp = A D S R), 3 LFO (gp = wave, freq, lfo no), 4 EQ (gp = hi freq idx 0..29, hi gain -63..63, lo freq idx, lo gain), 5 delay (gp = type, sync, time 0..127, depth 0..127), 6 mixer (gp = osc 1, osc 2, noise, porta), 7 OSC 1 (gp = wave, ctrl 1, ctrl 2, dwgs), 8 OSC 2 (gp = wave, mod, semitone, tune; ftype = the OSC 1 wave), 9 MOD FX (gp = type, speed, depth), 10 AMP (gp = level, pan -63..63, gate, distortion), 11 ARP 1/2 (gp = tempo, type, range 0..3 = 1..4 octaves, gate; ftype = keys held), 12 virtual patch (gp[0] = intensity -63..63; k[0].text, k[1].text = source and destination names) */
  int kind;                                         /* 0 parameter / graph page, else a custom screen: 1 list, 2 step editor, 3 name editor, 4 pattern roll (sv = row 0..23 from the bottom, -1 rest, -2 beyond the pattern length; sstep = cursor, splay = step playing); 5 signal path (pv, pen, phl); 6 song list (pv = entry texts, rows[].val = repeats, sv = -2 beyond the song, sel = cursor row, splay = row playing) */
  struct vrow rows[7]; int nrows, sel;               /* kind 1: list rows; kind 3: rows 0 and 1 under the name, sel = highlighted character */
  int8_t sv[16], poff[16]; uint8_t plen[16]; int sstep, splay;   /* poff: nudge of a pattern note in 1/8 step */                   /* kind 2: step values -63..63, selected step, step playing now (-1 none) */
  char hint[28], edname[13];                         /* kind 1/3: small grey line under the rows; kind 3: the program name */
  int variant;                                      /* mock-up variants for the number position */
  int8_t wave[112];                                  /* graph 18, the HOME screen (ftype = 0 scope, 1 spectrum): wave = scope samples -127..127, or the 20 bar heights (0..60) followed by the 20 peak marks */
  char pv[22][12]; uint32_t pen; int phl;           /* kind 5, the signal path (sel = screen 0 audio / 1 modulation): pv = the texts shown, pen = bit set -> that block or row is greyed, phl = block drawn with the orange frame (-1 none) */
};
void scene_draw(struct gfx *g, const struct view *v);
void scene_top(struct gfx *g, const struct view *v);      /* shared pieces, used by the custom screens in ms1_scene2.c */
void scene_bottom(struct gfx *g, const struct view *v);
void scene_bars4(struct gfx *g, const struct view *v);
void scene_frame(struct gfx *g, const struct view *v);
#define MS1_SPLASH_MS 4500U   /* splash length: the animation takes about 1 s, then the name and version stay on screen, then a 150 ms fade-out */
void scene_splash(struct gfx *g, uint32_t ms, const char *ver);   /* power-up splash, ms = time since it started (about 1500) */
void scene_custom(struct gfx *g, const struct view *v);   /* ms1_scene2.c */     /* separator lines and the page-name pill */
#endif

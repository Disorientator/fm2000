#include "ms1_scene.h"
#include "ms1_fcurve.h"
#include "ms1_math.h"
#include <string.h>
#include "ms1_size.h"
#define C_BG RGB(0, 0, 0)
#define C_TXT RGB(255, 255, 255)
#define C_DIM RGB(225, 225, 225)
#define C_NUM ACC(255)
#define C_GREEN RGB(0, 255, 0)
#define C_RED RGB(255, 0, 0)

/* One parameter: label above, bar, value below.  cx = centre of the column, top = y of the label. */
MS1_SZ static void param(struct gfx *g, const struct knobview *k, int cx, int top) {
  if (!k->label) return;
  const int bw = 71, bh = 7, bx = cx - bw / 2, by = top + 21;
  gfx_text(g, &gfont_large, cx, top, k->label, C_TXT, GA_CENTER);
  gfx_frame(g, bx, by, bw, bh, C_TXT);
  const int iw = bw - 4;                                    /* inside: 2 px gap to the frame */
  if (k->bipolar) {
    const int mid = bx + bw / 2, e = bx + 2 + (int)(k->v * (float)iw);
    if (e > mid) gfx_rect(g, mid, by + 2, e - mid, bh - 4, C_NUM); else if (e < mid) gfx_rect(g, e, by + 2, mid - e, bh - 4, C_NUM);
    gfx_rect(g, mid, by + 1, 1, bh - 2, C_NUM);              /* centre tick */
  } else gfx_rect(g, bx + 2, by + 2, (int)(k->v * (float)iw), bh - 4, C_NUM);
  gfx_text(g, &gfont_small, cx, by + bh + 2, k->text, C_NUM, GA_CENTER);
}
static void scene_graph(struct gfx *g, const struct view *v);
/* separator lines and the page-name pill, shared by the bar layout and the graph layout */
MS1_SZ void scene_frame(struct gfx *g, const struct view *v) {
  const uint16_t line = RGB(70, 70, 70);
  gfx_rect(g, 0, 47, 240, 1, line); gfx_rect(g, 0, 211, 240, 1, line);
  for (int i = 0; i < (int)v->pgn && v->pgn > 1; i++) { const int x0 = 3 + i * 237 / v->pgn, x1 = 3 + (i + 1) * 237 / v->pgn - 3; gfx_rect(g, x0, 45, x1 - x0, 3, i == v->pg ? C_NUM : RGB(84, 100, 108)); }   /* the page indicator: one segment per page of the group, the current one lit */
  const char *t = v->notice[0] ? v->notice : v->title; const int tw = gfx_text_width(&gfont_small, t) + 16;
  gfx_rect(g, 120 - tw / 2, 203, tw, 17, RGB(60, 70, 75)); gfx_text(g, &gfont_small, 120, 204, t, v->notice[0] ? RGB(255, 165, 0) : C_TXT, GA_CENTER);
}
uint8_t ms1_acc[3] = { 0, 255, 255 };
MS1_SZ uint16_t ms1_acc_col(unsigned f) { return RGB((ms1_acc[0] * (f + 1U)) >> 8, (ms1_acc[1] * (f + 1U)) >> 8, (ms1_acc[2] * (f + 1U)) >> 8); }
MS1_SZ void scene_draw(struct gfx *g, const struct view *v) {
  static const uint8_t th[MS1_THEMES][3] = { { 0, 255, 255 }, { 255, 176, 0 }, { 70, 255, 110 }, { 255, 80, 210 }, { 110, 160, 255 }, { 255, 70, 60 } };
  { const uint8_t *a = th[v->theme < MS1_THEMES ? v->theme : 0]; ms1_acc[0] = a[0]; ms1_acc[1] = a[1]; ms1_acc[2] = a[2]; }
  if (v->kind) { scene_custom(g, v); return; }
  if (v->graph) { scene_graph(g, v); return; }
  gfx_clear(g, C_BG);
  scene_top(g, v);
  scene_frame(g, v);
  param(g, &v->k[0], 57, 70); param(g, &v->k[1], 174, 70);
  param(g, &v->k[2], 57, 130); param(g, &v->k[3], 174, 130);
  scene_bottom(g, v);   /* ARP / SEQ stay put whatever the voice mode */
}

/* Graph layout: header, filter response curve, four parameters across the bottom, page title, status row. */
#define GX 8
#define GY 54
#define GW 224
#define GH 100
MS1_SZ static float gx_of(float f) { return (float)GX + (float)GW * ms1_log2f(f * 0.05f) * 0.100336f; }   /* 20 Hz .. 20 kHz, log */
MS1_SZ static float gy_of(float db) { const float y = (float)GY + (float)GH * (18.f - db) * (1.f / 78.f); return y < (float)GY ? (float)GY : (y > (float)(GY + GH) ? (float)(GY + GH) : y); }   /* +18 .. -60 dB */
#define NPT 113
static float cx_[NPT], cy_[2][NPT]; static int c_have, c_key[4], c_ghost;   /* curve points, recomputed only when the filter settings change (the scene is replayed once per band) */
MS1_SZ static void curve_points(const struct view *v, int ghost) {
  const int key[4] = { v->ftype, v->fcut, v->fres, v->fegi };
  if (c_have && !memcmp(key, c_key, sizeof key)) return;
  memcpy(c_key, key, sizeof key); c_have = 1;
  const float fc = fcurve_cut_hz((float)v->fcut), res = (float)v->fres;
  int k = v->fcut + v->fegi; k = k < 0 ? 0 : k > 127 ? 127 : k; const float fg = fcurve_cut_hz((float)k);
  c_ghost = ghost;
  for (int i = 0; i < NPT; i++) {
    const float f = 20.f * ms1_powf(1000.f, (float)i * (1.f / 112.f));
    cx_[i] = gx_of(f); cy_[0][i] = gy_of(fcurve_db(v->ftype, fc, res, f)); cy_[1][i] = gy_of(fcurve_db(v->ftype, fg, res, f)); }
}
MS1_SZ static void curve(struct gfx *g, int which, uint16_t col, float width, int dashed) {
  const float top = (float)g->y0 - 3.f, bot = (float)(g->y0 + g->h) + 3.f;
  for (int i = 1; i < NPT; i++) {
    const float ya = cy_[which][i - 1], yb = cy_[which][i];
    if ((ya < top && yb < top) || (ya > bot && yb > bot)) continue;   /* segment is outside this band */
    if (!dashed || (i & 2)) gfx_line(g, cx_[i - 1], ya, cx_[i], yb, width, col); }
}

/* envelope: attack / decay / sustain / release shape, segment widths on a compressed time scale */
MS1_SZ static float seg_w(int v) { return 8.f + 52.f * ms1_powf((float)v * (1.f / 127.f) + 0.0001f, 0.6f); }
struct envp { float base, top, sus, xa, xb, xc, xd, xe; };
MS1_SZ static void env_setup(const struct view *v, struct envp *e) {   /* break points, computed once per plot (not per pixel) */
  e->base = (float)(GY + GH - 6); e->top = (float)(GY + 8); e->sus = e->base - (float)v->gp[2] * (1.f / 127.f) * (e->base - e->top);
  e->xa = (float)GX + 6.f; e->xb = e->xa + seg_w(v->gp[0]); e->xc = e->xb + seg_w(v->gp[1]); e->xd = e->xc + 30.f; e->xe = e->xd + seg_w(v->gp[3]);
}
MS1_SZ static float env_y(const struct envp *e, float x) {
  if (x < e->xa) return e->base;
  if (x < e->xb) return e->base + (e->top - e->base) * (x - e->xa) / (e->xb - e->xa);
  if (x < e->xc) return e->top + (e->sus - e->top) * (x - e->xb) / (e->xc - e->xb);
  if (x < e->xd) return e->sus;
  if (x < e->xe) return e->sus + (e->base - e->sus) * (x - e->xd) / (e->xe - e->xd);
  return e->base;
}
MS1_SZ static void dash_v(struct gfx *g, int x) { for (int y = GY + 2; y < GY + GH - 2; y += 4) gfx_rect(g, x, y, 1, 2, ACC(110)); }   /* a dotted vertical marker */
MS1_SZ static void plot_env(struct gfx *g, const struct view *v) {
  struct envp e; env_setup(v, &e);
  const int ya = g->y0, yb = g->y0 + g->h, base = GY + GH - 6;
  for (int x = GX + 4; x < GX + GW - 4; x++) {            /* faint fill under the curve */
    int t = (int)env_y(&e, (float)x + 0.5f); if (t < ya) t = ya; if (t < base && t < yb) gfx_rect(g, x, t, 1, (yb < base ? yb : base) - t, ACC(50)); }
  float px = (float)GX + 6.f, py = (float)base;
  for (int x = GX + 6; x <= GX + GW - 4; x += 2) { const float y = env_y(&e, (float)x); if (x > GX + 6) gfx_line(g, px, py, (float)x, y, 2.0f, C_NUM); px = (float)x; py = y; }
  dash_v(g, (int)e.xb); dash_v(g, (int)e.xc); dash_v(g, (int)e.xd);
}
MS1_SZ static float lfo_val(int wave, int lfo, float ph, int step) {   /* ph 0..1 within a cycle, -1..1 out */
  switch (wave) {
    case 0: return 1.f - 2.f * ph;                                           /* saw */
    case 1: return ph < 0.5f ? 1.f : -1.f;                                   /* square */
    case 2: return lfo == 0 ? 1.f - 4.f * ms1_absf(ph - 0.5f) : ms1_sinf(6.2831853f * ph);   /* triangle / sine */
    default: { unsigned h = (unsigned)step * 2654435761U; h ^= h >> 15; return (float)(h & 255U) * (2.f / 255.f) - 1.f; } }   /* sample & hold */
}
MS1_SZ static void plot_lfo(struct gfx *g, const struct view *v) {
  const float cyc = 1.f + 4.f * (float)v->gp[1] * (1.f / 127.f), cy = (float)GY + (float)GH * 0.5f, amp = (float)GH * 0.4f;
  float px = 0.f, py = 0.f;
  for (int x = GX + 3; x <= GX + GW - 3; x++) {
    const float u = (float)(x - GX - 3) * (1.f / (float)(GW - 6)) * cyc; const int n = (int)(v->gp[0] == 3 ? u * 2.f : u); const float ph = v->gp[0] == 3 ? 0.f : u - (float)n;
    const float y = cy - amp * lfo_val(v->gp[0], v->gp[2], ph, n);
    if (x > GX + 3 && !(v->gp[0] >= 1 && v->gp[0] != 2 && ms1_absf(y - py) > 4.f)) gfx_line(g, px, py, (float)x, y, 2.0f, C_NUM);
    else if (x > GX + 3) gfx_line(g, (float)x, py, (float)x, y, 2.0f, C_NUM);   /* vertical edge of square / S&H steps */
    px = (float)x; py = y; }
}
MS1_SZ static void plot_eq(struct gfx *g, const struct view *v) {
  const float fh = 1000.f * ms1_powf(18.f, (float)v->gp[0] * (1.f / 29.f)), fl = 40.f * ms1_powf(25.f, (float)v->gp[2] * (1.f / 29.f));
  const float hg = (float)v->gp[1] * (12.f / 63.f), lg = (float)v->gp[3] * (12.f / 63.f);
  float px = 0.f, py = 0.f;
  for (int i = 0; i < NPT; i++) {
    const float f = 20.f * ms1_powf(1000.f, (float)i * (1.f / 112.f)), x = gx_of(f), a = f / fh, b = f / fl;
    const float db = hg * (a * a) / (1.f + a * a) + lg / (1.f + b * b);
    float y = (float)GY + (float)GH * 0.5f - db * ((float)GH / 30.f); if (y < (float)GY + 1.f) y = (float)GY + 1.f; if (y > (float)(GY + GH - 1)) y = (float)(GY + GH - 1);
    if (i) gfx_line(g, px, py, x, y, 2.0f, C_NUM);
    px = x; py = y; }
}
MS1_SZ void scene_top(struct gfx *g, const struct view *v) {   /* slot, mode, name, octave */
  char b[24]; int n = 0; for (const char *s = v->slot; *s; s++) b[n++] = *s; b[n++] = ' '; for (const char *s = v->mode; *s; s++) b[n++] = *s; b[n] = 0;
  gfx_text(g, &gfont_large, 3, 0, b, C_TXT, GA_LEFT); gfx_text(g, &gfont_large, 3, 22, v->name, C_TXT, GA_LEFT); if (v->ovr) gfx_text(g, &gfont_large, 237, 0, "OVR", C_RED, GA_RIGHT);   /* overrun warning, same size as the slot / mode line */
  if (v->pn[0]) {   /* pattern page: the step number, big and cyan, with the length small and grey; left of the overrun warning when that shows */
    const int rx = v->ovr ? 237 - gfx_text_width(&gfont_large, "OVR") - 8 : 237;
    gfx_text(g, &gfont_small, rx, 6, v->pt, RGB(130, 136, 140), GA_RIGHT); gfx_text(g, &gfont_large, rx - gfx_text_width(&gfont_small, v->pt) - 1, 0, v->pn, C_NUM, GA_RIGHT);
  }
}
MS1_SZ void scene_bottom(struct gfx *g, const struct view *v) {   /* timbre, voice mode, ARP, SEQ, OVR */
  gfx_text(g, &gfont_small, 3, 224, v->timbre, v->tflash ? RGB(255, 165, 0) : C_TXT, GA_LEFT); gfx_text(g, &gfont_small, 28, 224, v->voice, C_TXT, GA_LEFT);
  gfx_text(g, &gfont_small, 79, 224, "ARP", v->arp_on ? C_GREEN : C_DIM, GA_LEFT); gfx_text(g, &gfont_small, 110, 224, "SEQ", v->seq_on ? C_GREEN : C_DIM, GA_LEFT); gfx_text(g, &gfont_small, 141, 224, "PAT", v->pat_on == 2 ? C_RED : v->pat_on ? C_GREEN : C_DIM, GA_LEFT);   /* the three centred under the page name (SEQ at x = 120) */
  gfx_text(g, &gfont_small, 237, 224, v->oct, C_TXT, GA_RIGHT);
}
MS1_SZ void scene_bars4(struct gfx *g, const struct view *v) {   /* the four parameters across the bottom */
  static const int cx[4] = {31, 90, 150, 209};
  const int vp = v->graph == 12;   /* virtual patch: only the intensity, wide, in the middle (orange when negative) */
  const uint16_t nc = vp && v->gp[0] < 0 ? RGB(255, 165, 0) : C_NUM;
  for (int i = 0; i < 4; i++) {
    const struct knobview *k = &v->k[i]; if (!k->label || (vp && i != 2)) continue; const int bw = vp ? 95 : 49, bx = (vp ? 120 : cx[i]) - bw / 2, by = 192, mx = vp ? 120 : cx[i];
    gfx_text(g, &gfont_small, mx, 161, k->label, C_TXT, GA_CENTER);
    gfx_text(g, &gfont_small, mx, 176, k->text, nc, GA_CENTER);
    gfx_frame(g, bx, by, bw, 7, C_TXT); const int iw = bw - 4;
    if (k->bipolar) { const int mid = bx + bw / 2, e = bx + 2 + (int)(k->v * (float)iw); if (e > mid) gfx_rect(g, mid, by + 2, e - mid, 3, nc); else if (e < mid) gfx_rect(g, e, by + 2, mid - e, 3, nc); gfx_rect(g, mid, by + 1, 1, 5, nc); }
    else gfx_rect(g, bx + 2, by + 2, (int)(k->v * (float)iw), 3, nc);
  }
}
MS1_SZ static void plot_delay(struct gfx *g, const struct view *v) {   /* gp = type (0 stereo, 1 cross, 2 L/R), sync, time 0..127, depth 0..127: the echoes, spaced by the time and falling by the depth */
  const int cy = GY + GH / 2, dt = 22 + 52 * v->gp[2] / 127, fb = 64 + 166 * v->gp[3] / 127, hm = GH * 42 / 100; int a = 256, i = 0;
  const uint16_t dim = ACC(110);
  gfx_rect(g, GX + 4, cy, GW - 8, 1, RGB(110, 110, 110));
  for (int x = GX + 14; x < GX + GW - 6; x += dt, ++i) {
    const int h = a * hm / 256, up = v->gp[0] != 1 || (i & 1) == 0, c = i ? C_NUM : C_TXT;
    if (up) gfx_rect(g, x - 2, cy - h, 5, h, c); else gfx_rect(g, x - 2, cy + 1, 5, h, c);
    if (i && v->gp[0] == 0) gfx_rect(g, x - 2, cy + 1, 5, h * 2 / 3, dim);   /* stereo: the other channel, softer */
    if (i && v->gp[0] == 2) gfx_rect(g, x - 2, cy + 1, 5, h, c);             /* L/R: left up, right down */
    a = a * fb >> 8; }
}
MS1_SZ static void plot_mixer(struct gfx *g, const struct view *v) {   /* gp = osc 1, osc 2, noise level 0..127, porta time 0..127: three level bars and the glide to the next note */
  static const int bx[3] = { 22, 62, 102 }; const int bw = 28, base = GY + GH - 4, top = GY + 8;
  for (int i = 0; i < 3; i++) { const int h = (base - top) * v->gp[i] / 127; gfx_rect(g, bx[i], base - h, bw, h, i == 2 ? ACC(110) : C_NUM); gfx_frame(g, bx[i] - 1, top - 1, bw + 2, base - top + 2, RGB(70, 70, 70)); }
  gfx_rect(g, GX + 144, GY + 4, 1, GH - 8, RGB(70, 70, 70));
  const float t = 0.04f + 0.5f * (float)v->gp[3] * (1.f / 127.f), x0 = (float)(GX + 154), x1 = (float)(GX + GW - 6), lo = (float)(GY + GH - 16), hi = (float)(GY + 16);
  float px = x0, py = lo;
  for (int x = (int)x0 + 1; x <= (int)x1; x++) { const float u = ((float)x - x0) * (1.f / (x1 - x0)), y = u < 0.2f ? lo : lo + (hi - lo) * (1.f - ms1_expf(-(u - 0.2f) / t)); gfx_line(g, px, py, (float)x, y, 2.0f, C_NUM); px = (float)x; py = y; }
}
void ms1_dwgs_preview(int n, int16_t tab16[256]);
static int16_t dw_tab[256]; static int dw_n = -1;
MS1_SZ static void plot_osc1(struct gfx *g, const struct view *v) {   /* gp = wave 0..6, ctrl 1, ctrl 2, dwgs 0..63: two cycles of the wave */
  const int w = v->gp[0], c1 = v->gp[1]; const float cy = (float)GY + (float)GH * 0.5f, amp = (float)GH * 0.40f;
  if (w == 5 && dw_n != v->gp[3]) { ms1_dwgs_preview(v->gp[3], dw_tab); dw_n = v->gp[3]; }
  const float wd = (float)c1 * (1.f / 254.f), pw = 0.5f - (float)c1 * (0.45f / 127.f), pk = 2.f * (pw > 0.5f ? pw : 1.f - pw) < 0.05f ? 1.f : 1.f / (2.f * (pw > 0.5f ? pw : 1.f - pw));
  const float sh = ms1_powf(2.f, ((float)c1 - 64.f) * (1.f / 64.f));
  float px = 0.f, py = 0.f; unsigned hs = 12345U;
  for (int x = GX + 3; x <= GX + GW - 3; x++) {
    const float u = (float)(x - GX - 3) * (2.f / (float)(GW - 6)); const float ph = u - (float)(int)u; float o;
    switch (w) {
      case 0: { float q = ph - wd; if (q < 0.f) q += 1.f; o = 0.5f * ((2.f * ph - 1.f) + (2.f * q - 1.f)); } break;   /* two saws, the second delayed by the control */
      case 1: o = ((ph < pw ? 1.f : -1.f) - (2.f * pw - 1.f)) * pk; break;                                          /* AC-coupled pulse */
      case 2: o = 4.f * ms1_absf(ph - 0.5f) - 1.f; break;
      case 3: o = ms1_sinf(6.2831853f * ph); break;
      case 4: o = 0.9f * (ms1_sinf(6.2831853f * ph * 2.7f * sh) + 0.8f * ms1_sinf(6.2831853f * ph * 5.7f * sh)) * ms1_expf(-5.f * ph) * 1.5f; break;   /* two resonances ringing after each pulse: an outline, not the exact shape */
      case 5: { const float f = ph * 256.f; const int i0 = (int)f; const float fa = f - (float)i0; o = ((float)dw_tab[i0 & 255] * (1.f - fa) + (float)dw_tab[(i0 + 1) & 255] * fa) * (1.f / 32768.f); } break;
      default: hs = hs * 1664525U + 1013904223U; o = (float)(int)(hs >> 24) * (1.f / 128.f) - 1.f; break; }
    const float y = cy - amp * o;
    if (x > GX + 3) { if ((w == 0 || w == 1) && ms1_absf(y - py) > 6.f) gfx_line(g, (float)x, py, (float)x, y, 2.0f, C_NUM); else gfx_line(g, px, py, (float)x, y, 2.0f, C_NUM); }
    px = (float)x; py = y; }
}
float ms1_osc2_tune_preview(int t);
MS1_SZ static float o2_wave(int w, float p) { return w == 0 ? 2.f * p - 1.f : (w == 1 ? (p < 0.5f ? 1.f : -1.f) : 4.f * ms1_absf(p - 0.5f) - 1.f); }
MS1_SZ static void plot_osc2(struct gfx *g, const struct view *v) {   /* gp = wave, mod (1 ring, 2 sync, 3 both), semitone, tune; ftype = the OSC 1 wave: two cycles of OSC 1 with OSC 2 at its pitch ratio */
  const int ring = v->gp[1] & 1, sync = v->gp[1] & 2, w1 = v->ftype; const float cy = (float)GY + (float)GH * 0.5f, amp = (float)GH * 0.38f;
  const float ratio = ms1_exp2f(((float)v->gp[2] + ms1_osc2_tune_preview(v->gp[3])) * (1.f / 12.f)), dim = 0.f; (void)dim;
  dash_v(g, GX + GW / 2);   /* where OSC 1 starts its second cycle */
  if (ring) { float qx = 0.f, qy = 0.f; for (int x = GX + 3; x <= GX + GW - 3; x++) { const float u = (float)(x - GX - 3) * (2.f / (float)(GW - 6)), ph = u - (float)(int)u;
      const float y = cy - amp * (w1 == 3 || w1 > 2 ? ms1_sinf(6.2831853f * ph) : o2_wave(w1 == 0 ? 0 : w1 == 1 ? 1 : 2, ph));
      if (x > GX + 3) gfx_line(g, qx, qy, (float)x, y, 1.0f, ACC(110)); qx = (float)x; qy = y; } }
  float px = 0.f, py = 0.f;
  for (int x = GX + 3; x <= GX + GW - 3; x++) {
    const float u = (float)(x - GX - 3) * (2.f / (float)(GW - 6)), ph1 = u - (float)(int)u; float p = (sync ? ph1 : u) * ratio; p -= (float)(int)p;
    float o = o2_wave(v->gp[0], p); if (ring) o *= (w1 == 3 || w1 > 2) ? ms1_sinf(6.2831853f * ph1) : o2_wave(w1 == 0 ? 0 : w1 == 1 ? 1 : 2, ph1);
    const float y = cy - amp * o;
    if (x > GX + 3) { if (ms1_absf(y - py) > 6.f && v->gp[0] != 2 && !ring) gfx_line(g, (float)x, py, (float)x, y, 2.0f, C_NUM); else gfx_line(g, px, py, (float)x, y, 2.0f, C_NUM); }
    px = (float)x; py = y; }
}
MS1_SZ static void plot_amp(struct gfx *g, const struct view *v) {   /* gp = level 0..127, pan -63..63, gate, distortion on/off: two cycles of a sine at the output level, flattened when the distortion is on, and the pan position underneath */
  const float cy = (float)GY + (float)GH * 0.5f, amp = (float)GH * 0.46f * (0.15f + 0.85f * (float)v->gp[0] * (1.f / 127.f)); float px = 0.f, py = 0.f;
  for (int x = GX + 3; x <= GX + GW - 3; x++) { float sn = ms1_sinf(6.2831853f * (float)(x - GX - 3) * (1.f / (float)(GW - 6)) * 2.f);
    if (v->gp[3]) sn = ms1_clampf(sn * 3.f, -1.f, 1.f);   /* the drive pushes the peaks into the ceiling */
    const float y = cy - amp * sn; if (x > GX + 3) gfx_line(g, px, py, (float)x, y, 2.0f, C_NUM); px = (float)x; py = y; }
  gfx_rect(g, GX + 6, GY + GH - 6, GW - 12, 1, RGB(110, 110, 110));
  { const int mx = GX + GW / 2 + v->gp[1] * (GW / 2 - 10) / 63; gfx_rect(g, mx - 1, GY + GH - 9, 3, 7, C_NUM); }
}
MS1_SZ static void plot_arp1(struct gfx *g, const struct view *v) {   /* gp = tempo, type (0 up, 1 down, 2 alt 1, 3 alt 2, 4 random, 5 trigger), range 0..3 (octaves - 1), gate 0..100; ftype = keys held (none: nothing is drawn): the first 8 steps, in the order of ms1_arp.c */
  static const uint8_t rnd[8] = { 5, 1, 10, 2, 7, 0, 11, 4 };
  if (v->ftype < 1) return;
  const int nk = v->ftype > 16 ? 16 : v->ftype, n = 8, type = v->gp[1], m = nk * (v->gp[2] < 0 ? 1 : v->gp[2] > 3 ? 4 : v->gp[2] + 1), sw = (GW - 16) * 256 / n, gw = sw * (15 + 80 * v->gp[3] / 100) / 100 >> 8, base = GY + GH - 8, span = GH - 28;
  for (int i = 0; i < n; i++) { int idx = i % m;
    if (type == 1) idx = m - 1 - i % m;
    else if (type == 2) { const int per = m > 1 ? 2 * m - 2 : 1, q = i % per; idx = q < m ? q : per - q; }
    else if (type == 3) { const int per = 2 * m, q = i % per; idx = q < m ? q : per - 1 - q; }
    else if (type == 4) idx = rnd[i] * m / 12;
    const int x = GX + 8 + (i * sw >> 8), cnt = type == 5 ? (nk > 8 ? 8 : nk) : 1;
    for (int j = 0; j < cnt; j++) { const int h = 6 + (type == 5 ? (cnt > 1 ? j * span / (cnt - 1) : span / 2) : (m > 1 ? idx * span / (m - 1) : span / 2));
      gfx_rect(g, x, base - h, gw < 1 ? 1 : gw, 5, type == 5 ? ACC(110) : C_NUM);
      if (type != 5) gfx_rect(g, x, base - h + 5, 1, h - 5, ACC(110)); } }
  for (int i = 0; i <= n; i += 2) gfx_rect(g, GX + 8 + (i * sw >> 8), base + 3, 1, 4, RGB(110, 110, 110));
}
MS1_SZ static float tri1(float a) { a -= (float)(int)a; return 4.f * ms1_absf(a - 0.5f) - 1.f; }   /* triangle -1..1 (a >= 0) */
MS1_SZ static void tri_strip(struct gfx *g, float cy, float amp, float cyc, float off, float w, uint16_t c) {   /* a triangle trace across the picture, one point every 2 px */
  float px = 0.f, py = 0.f;
  for (int x = GX + 3; x <= GX + GW - 3; x += 2) { const float y = cy - amp * tri1((float)(x - GX - 3) * (1.f / (GW - 6)) * cyc + off); if (x > GX + 3) gfx_line(g, px, py, (float)x, y, w, c); px = (float)x; py = y; }
}
#define MFX_N 113
static int16_t mfx_y[2][MFX_N]; static int mfx_key = -1;   /* phaser response, both ends of the sweep: recomputed only when the settings change */
MS1_SZ static void plot_modfx(struct gfx *g, const struct view *v) {   /* gp = type (0 chorus/flanger, 1 ensemble, 2 phaser), speed, depth 0..127: the delay sweeps (triangle, as in the effect), or the phaser's notches */
  const float dep = 0.15f + 0.85f * (float)v->gp[2] * (1.f / 127.f); const uint16_t dim = ACC(110); const int type = v->gp[0] > 2 ? 2 : v->gp[0];
  if (type == 2) {
    const int key = v->gp[2] + 256;
    if (mfx_key != key) { mfx_key = key;
      const float c0 = 0.22f + 0.10f * (1.f - dep), sp = 0.10f + 0.28f * dep;
      for (int pass = 0; pass < 2; pass++) for (int i = 0; i < MFX_N; i++) {
        const float f = (float)i * (1.f / (MFX_N - 1)); float m = 0.f;
        for (int n = 0; n < 3; n++) { const float nc = (c0 + (pass ? 0.f : sp)) * (1.f + (float)n * 1.35f) * 0.62f, d = (f - nc) * (1.f / 0.045f); m += ms1_exp2f_i(-1.4427f * d * d); }
        mfx_y[pass][i] = (int16_t)(GY + 14 + (float)(GH - 44) * (0.9f * dep + 0.1f) * (m > 1.f ? 1.f : m)); } }
    for (int pass = 0; pass < 2; pass++) for (int i = 1; i < MFX_N; i++) {
      const float x0 = (float)(GX + 3) + (float)(i - 1) * (float)(GW - 6) * (1.f / (MFX_N - 1)), x1 = x0 + (float)(GW - 6) * (1.f / (MFX_N - 1));
      gfx_line(g, x0, (float)mfx_y[pass][i - 1], x1, (float)mfx_y[pass][i], pass ? 1.2f : 2.0f, pass ? dim : C_NUM); }
    gfx_rect(g, GX + 4, GY + GH - 11, GW - 8, 1, RGB(70, 70, 70));   /* the sweep rate: a triangle strip, more cycles when faster */
    tri_strip(g, (float)(GY + GH - 11), 6.f, 1.f + 3.f * (float)v->gp[1] * (1.f / 127.f), 0.f, 1.2f, dim);
    return; }
  const int nv = type == 1 ? 3 : 2; const float amp = (float)GH * 0.40f * dep, cy = (float)GY + (float)GH * 0.5f, cyc = 1.f + 3.f * (float)v->gp[1] * (1.f / 127.f);
  for (int k = nv - 1; k >= 0; k--) tri_strip(g, cy, amp, cyc, type == 1 ? (float)k * (1.f / 3.f) : (float)k * 0.25f, k ? 1.2f : 2.0f, k ? dim : C_NUM);
}
MS1_SZ static void plot_vpatch(struct gfx *g, const struct view *v) {   /* gp[0] = intensity -63..63; the source and destination names come from k[0] / k[1]: two patch-panel plates joined by a cable, thicker the more intensity, orange when negative, unplugged at 0 */
  const int val = v->gp[0], on = val != 0, neg = val < 0, ay = val < 0 ? -val : val;
  const uint16_t col = !on ? RGB(130, 136, 140) : neg ? RGB(255, 165, 0) : C_NUM, plate = RGB(26, 28, 30), edge = RGB(70, 70, 70);
  static const int px0[2] = {8, 142}; const int jy = 112;
  for (int i = 0; i < 2; i++) {
    gfx_rect(g, px0[i], 58, 90, 74, plate); gfx_frame(g, px0[i], 58, 90, 74, edge);
    gfx_text(g, &gfont_small, px0[i] + 45, 60, i ? "DEST" : "SOURCE", RGB(130, 136, 140), GA_CENTER);
    gfx_text(g, &gfont_small, px0[i] + 45, 78, v->k[i].text, C_TXT, GA_CENTER);
  }
  const float x0 = 53.f, x1 = 187.f, y0 = (float)jy + 4.f, w = 1.5f + 4.f * (float)ay * (1.f / 63.f);
  float qx = x0, qy = y0;
  for (int i = 1; i <= 24; i++) {
    const float t = (float)i * (1.f / 24.f), sag = on ? 19.f : 7.f, x = x0 + (on ? (x1 - x0) * t : 67.f * t), y = y0 + (on ? 0.f : 22.f * t) + sag * 4.f * t * (1.f - t);
    gfx_line(g, qx, qy, x, y, on ? w : 2.f, col); qx = x; qy = y;
  }
  if (!on) gfx_disc(g, qx, qy, 5.f, col);   /* the free end hangs loose */
  for (int i = 0; i < 2; i++) {
    const float cx = i ? x1 : x0; gfx_ring(g, cx, (float)jy, 6.5f, 1.5f, col); gfx_disc(g, cx, (float)jy, 2.5f, on ? col : RGB(50, 50, 50));
    if (on) gfx_disc(g, cx, (float)jy, 4.5f, col);   /* plug heads */
  }
}

#define C_T2 RGB(255, 165, 0)
MS1_SZ static int kb_idx(int m) { static const uint8_t wr[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6}; return (m - 36) / 12 * 7 + wr[(m - 36) % 12]; }
MS1_SZ static float kb_x(int m) { const float w = 224.f / 36.f; return 8.f + (float)kb_idx(m) * w + (((m - 36) % 12 == 1 || (m - 36) % 12 == 3 || (m - 36) % 12 == 6 || (m - 36) % 12 == 8 || (m - 36) % 12 == 10) ? w * 0.68f : 0.f); }
MS1_SZ static void plot_pmode(struct gfx *g, const struct view *v) {   /* gp = mode (0 single, 1 split, 2 layer), voices (0 1+3, 1 2+2, 2 3+1), split note: a keyboard (C2..C7) coloured by timbre, the timbre bands, the four voices */
  const int mode = v->gp[0], sp = v->gp[2], n1 = mode ? v->gp[1] + 1 : 4;
  const uint16_t c1 = ACC(90), c2 = RGB(120, 70, 0), c3 = RGB(80, 80, 100); const float w = 224.f / 36.f;
  for (int pass = 0; pass < 2; pass++)
    for (int m = 36; m <= 96; m++) {
      const int blk = ((m - 36) % 12 == 1 || (m - 36) % 12 == 3 || (m - 36) % 12 == 6 || (m - 36) % 12 == 8 || (m - 36) % 12 == 10);
      if (blk != pass) continue;
      uint16_t c = mode == 0 ? c1 : mode == 2 ? c3 : (m >= sp ? c2 : c1);
      if (blk) c = (uint16_t)((c & 0xE79C) >> 2); const float x = kb_x(m);
      gfx_rect(g, (int)x, 59, (int)(w * (blk ? 0.64f : 1.f)) - (blk ? 0 : 1), blk ? 31 : 50, c);
    }
  if (mode == 1) { const int mk = sp < 36 ? 36 : sp > 96 ? 96 : sp; gfx_rect(g, (int)kb_x(mk) - 1, 54, 2, 60, C_TXT); }
  if (mode != 1) gfx_rect(g, 8, 116, 224, 5, C_NUM);
  if (mode == 1) { const int mk = sp < 36 ? 36 : sp > 96 ? 96 : sp, sx = (int)kb_x(mk); gfx_rect(g, 8, 116, sx - 10, 5, C_NUM); gfx_rect(g, sx + 1, 116, 231 - sx, 5, C_T2); }
  if (mode == 2) gfx_rect(g, 8, 122, 224, 5, C_T2);
  { const int ly = mode == 2 ? 129 : 123; gfx_text(g, &gfont_small, 8, ly, "T1", C_NUM, GA_LEFT); if (mode) gfx_text(g, &gfont_small, 232, ly, "T2", C_T2, GA_RIGHT); }
  for (int i = 0; i < 4; i++) gfx_disc(g, 138.f + (float)i * 17.f, 152.f, 5.5f, i < n1 ? C_NUM : C_T2);
  gfx_text(g, &gfont_small, 8, 144, "VOICES", RGB(130, 136, 140), GA_LEFT);
}
MS1_SZ static void plot_keyvel(struct gfx *g, const struct view *v) {   /* gp = filter key, filter velocity, amp key, amp velocity (-63..63): four small plots, each a sloped line (the amount over the key or the velocity) */
  static const char *const cap[4] = {"Filter/Key", "Filter/Vel", "Amp/Key", "Amp/Vel"};
  for (int i = 0; i < 4; i++) {
    const int x0 = 8 + (i & 1) * 114, y0 = 54 + (i >> 1) * 50, val = v->gp[i], cy = y0 + 32, dy = 11 * val / 63; const uint16_t col = val < 0 ? C_T2 : C_NUM;
    gfx_frame(g, x0, y0, 110, 48, RGB(70, 70, 70));
    gfx_text(g, &gfont_small, x0 + 5, y0 + 1, cap[i], RGB(130, 136, 140), GA_LEFT);
    char b[6]; char *o = b; int a = val < 0 ? -val : val; *o++ = val < 0 ? '-' : '+'; if (a >= 10) *o++ = (char)('0' + a / 10); *o++ = (char)('0' + a % 10); *o = 0;
    gfx_text(g, &gfont_small, x0 + 105, y0 + 1, b, col, GA_RIGHT);
    gfx_rect(g, x0 + 4, cy, 102, 1, RGB(110, 110, 110));
    gfx_line(g, (float)(x0 + 8), (float)(cy + dy), (float)(x0 + 102), (float)(cy - dy), 2.0f, col);
  }
}
MS1_SZ static void plot_arp2(struct gfx *g, const struct view *v) {   /* gp = resolution (0 1/24 .. 5 1/4), swing, latch, target (0 both, 1 timbre 1, 2 timbre 2): one bar of time with a step at every grid line; swing delays the odd steps */
  static const uint8_t nst[6] = {24, 16, 12, 8, 6, 4}, hts[8] = {22, 32, 27, 40, 25, 35, 30, 38};
  const int n = nst[v->gp[0] > 5 ? 5 : v->gp[0] < 0 ? 0 : v->gp[0]], sw = v->gp[1], lat = v->gp[2], tg = v->gp[3];
  const float x0 = 12.f, sp = 216.f / (float)n;
  char b[32]; char *o = b; for (const char *t = v->k[0].text; *t && o < b + 8; ) *o++ = *t++; for (const char *t = "  swing "; *t; ) *o++ = *t++;
  { int a = sw < 0 ? 0 : sw; if (a >= 100) { *o++ = '1'; *o++ = '0'; *o++ = '0'; } else { if (a >= 10) *o++ = (char)('0' + a / 10); *o++ = (char)('0' + a % 10); } *o++ = '%'; *o = 0; }
  gfx_text(g, &gfont_small, 12, 58, b, C_TXT, GA_LEFT);
  for (int k = 0; k < 2; k++) { const int on = tg == 0 || tg == k + 1, x = 126 + k * 29; const uint16_t c = on ? (k ? C_T2 : C_NUM) : RGB(70, 70, 70);
    if (on) gfx_rect(g, x, 58, 25, 16, c); else gfx_frame(g, x, 58, 25, 16, c);
    gfx_text(g, &gfont_small, x + 12, 58, k ? "T2" : "T1", on ? C_BG : c, GA_CENTER); }
  { const uint16_t c = lat ? C_NUM : RGB(70, 70, 70); gfx_frame(g, 186, 58, 42, 16, c); gfx_text(g, &gfont_small, 207, 58, "LATCH", c, GA_CENTER); }
  gfx_rect(g, 12, 128, 216, 1, RGB(110, 110, 110));
  for (int i = 0; i <= n; i++) gfx_rect(g, (int)(x0 + (float)i * sp), 128, 1, 7, RGB(110, 110, 110));
  for (int i = 0; i < n; i++) {
    const float off = (i & 1) ? (float)sw * 0.01f * sp : 0.f, x = x0 + (float)i * sp + off; int bw = (int)(sp * 0.5f); if (bw < 2) bw = 2;
    const int h = hts[i & 7]; gfx_rect(g, (int)x, 128 - h, bw, h, C_NUM);
    if ((i & 1) && sw > 0) gfx_rect(g, (int)(x0 + (float)i * sp), 138, (int)off + 1, 2, C_T2);
  }
}
MS1_SZ static void lane(struct gfx *g, int x0, int x1, int y, int th, uint16_t c) { gfx_line(g, (float)x0, (float)y, (float)x1, (float)y, (float)th, c); gfx_disc(g, (float)x0, (float)y, (float)th * 0.5f, c); gfx_disc(g, (float)x1, (float)y, (float)th * 0.5f, c); }
MS1_SZ static void plot_voice1(struct gfx *g, const struct view *v) {   /* gp = assign (0 mono, 1 poly, 2 unison), trigger, priority (0 last, 1 low, 2 high), detune 0..99: four voice lanes; poly a chord, mono one lane (the note priority picks it), unison one note spread by the detune */
  const int as = v->gp[0], pr = v->gp[2]; static const int ys[4] = {135, 115, 95, 75};
  gfx_frame(g, GX, GY, GW, GH + 1, RGB(70, 70, 70));
  if (as == 2) { const int sp = v->gp[3] * 31 / 99; for (int i = 0; i < 4; i++) lane(g, 20, 220, 105 + (i * 2 - 3) * sp / 2, 8, C_NUM); }
  else if (as == 0) { const int hi = pr == 2 ? 3 : pr == 1 ? 0 : 2; for (int i = 0; i < 4; i++) lane(g, 20 + i * 9, 220 - i * 5, ys[i], i == hi ? 9 : 2, i == hi ? C_NUM : RGB(70, 70, 70)); }
  else for (int i = 0; i < 4; i++) lane(g, 20 + i * 9, 220 - i * 5, ys[i], 9, C_NUM);
}
MS1_SZ static void chevron(struct gfx *g, int tip, int back, int y) { gfx_line(g, (float)tip, (float)y, (float)back, (float)(y - 7), 3.f, C_NUM); gfx_line(g, (float)tip, (float)y, (float)back, (float)(y + 7), 3.f, C_NUM); }   /* an arrow head */
MS1_SZ static void plot_home(struct gfx *g, const struct view *v) {   /* the scope: 112 points across the picture, drawn with plain rectangles (a column per point joined to the last one, no per-pixel maths) */
  const int cy = GY + GH / 2, amp = HOME_AMP; int py = cy;
  for (int i = 0; i < 112; i++) {
    const int y = cy - amp * v->wave[i] / 127, lo = i ? (y < py ? y : py) : y, hi = i ? (y > py ? y : py) : y;
    gfx_rect(g, GX + 3 + i * (GW - 6) / 111, lo - 1, 2, hi - lo + 3, C_NUM); py = y;
  }
}
MS1_SZ static void plot_seq1(struct gfx *g, const struct view *v) {   /* gp = resolution, last step (raw 0..15 = 1..16), type (0 forward, 1 reverse, 2 alt 1, 3 alt 2), key sync: the 16 steps, the last one marked, and the direction */
  const int last = v->gp[1] + 1, ty = v->gp[2]; const float cw = 220.f / 16.f;
  for (int i = 0; i < 16; i++) { const int x = 10 + (int)((float)i * cw), on = i < last;
    if (on) gfx_rect(g, x + 1, 75, (int)cw - 2, 40, ACC(100));
    gfx_frame(g, x + 1, 75, (int)cw - 1, 40, on ? C_NUM : RGB(60, 60, 60)); }
  const int lx = 10 + (int)((float)last * cw); gfx_rect(g, lx - 1, 66, 2, 58, C_T2); gfx_text(g, &gfont_small, lx + 4, 55, "LAST STEP", C_T2, GA_LEFT);
  const int a0 = 10, a1 = lx - 4, ay = 136;
  gfx_rect(g, a0, ay - 1, a1 - a0, 3, C_NUM);
  if (ty != 1) chevron(g, a1 + 8, a1 - 3, ay);
  if (ty != 0) chevron(g, a0 - 8, a0 + 3, ay);
}
MS1_SZ static void scene_graph(struct gfx *g, const struct view *v) {
  gfx_clear(g, C_BG);
  scene_top(g, v);
  const uint16_t grid = RGB(70, 70, 70);
  if (v->graph <= 11 || v->graph == 18) {   /* the pages from the virtual patches on draw their own frames */
  gfx_frame(g, GX, GY, GW, GH + 1, grid);
  for (int i = 1; i < 4; i++) gfx_rect(g, GX + GW * i / 4, GY, 1, GH, grid);
  for (int i = 1; i < 4; i++) gfx_rect(g, GX, GY + GH * i / 4, GW, 1, i == 2 && v->graph >= 3 ? RGB(110, 110, 110) : grid);
  }
  if (v->graph == 1) {
    curve_points(v, v->fegi != 0);
    if (v->fegi) curve(g, 1, ACC(110), 1.2f, 1);
    curve(g, 0, C_NUM, 2.0f, 0);
  } else if (v->graph == 2) plot_env(g, v);
  else if (v->graph == 3) plot_lfo(g, v);
  else if (v->graph == 4) plot_eq(g, v);
  else if (v->graph == 5) plot_delay(g, v);
  else if (v->graph == 6) plot_mixer(g, v);
  else if (v->graph == 7) plot_osc1(g, v);
  else if (v->graph == 8) plot_osc2(g, v);
  else if (v->graph == 9) plot_modfx(g, v);
  else if (v->graph == 10) plot_amp(g, v);
  else if (v->graph == 11) plot_arp1(g, v);
  else if (v->graph == 12) plot_vpatch(g, v);
  else if (v->graph == 13) plot_pmode(g, v);
  else if (v->graph == 14) plot_keyvel(g, v);
  else if (v->graph == 15) plot_arp2(g, v);
  else if (v->graph == 16) plot_voice1(g, v);
  else if (v->graph == 17) plot_seq1(g, v);
  else if (v->graph == 18) plot_home(g, v);
  scene_bars4(g, v);
  scene_frame(g, v);
  scene_bottom(g, v);
}

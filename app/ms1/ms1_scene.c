#include "ms1_scene.h"
#include "ms1_fcurve.h"
#include "ms1_math.h"
#include <string.h>
#include "ms1_size.h"
#define C_BG RGB(0, 0, 0)
#define C_TXT RGB(255, 255, 255)
#define C_DIM RGB(225, 225, 225)
#define C_NUM RGB(0, 255, 255)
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
  const char *t = v->notice[0] ? v->notice : v->title; const int tw = gfx_text_width(&gfont_small, t) + 16;
  gfx_rect(g, 120 - tw / 2, 203, tw, 17, RGB(60, 70, 75)); gfx_text(g, &gfont_small, 120, 204, t, v->notice[0] ? RGB(255, 165, 0) : C_TXT, GA_CENTER);
}
MS1_SZ void scene_draw(struct gfx *g, const struct view *v) {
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
MS1_SZ static void plot_env(struct gfx *g, const struct view *v) {
  struct envp e; env_setup(v, &e);
  const int ya = g->y0, yb = g->y0 + g->h, base = GY + GH - 6;
  for (int x = GX + 4; x < GX + GW - 4; x++) {            /* faint fill under the curve */
    int t = (int)env_y(&e, (float)x + 0.5f); if (t < ya) t = ya; if (t < base && t < yb) gfx_rect(g, x, t, 1, (yb < base ? yb : base) - t, RGB(0, 50, 56)); }
  float px = (float)GX + 6.f, py = (float)base;
  for (int x = GX + 6; x <= GX + GW - 4; x += 2) { const float y = env_y(&e, (float)x); if (x > GX + 6) gfx_line(g, px, py, (float)x, y, 2.0f, C_NUM); px = (float)x; py = y; }
  { const uint16_t d = RGB(0, 110, 120);
    for (int y = GY + 2; y < GY + GH - 2; y += 4) { gfx_rect(g, (int)e.xb, y, 1, 2, d); gfx_rect(g, (int)e.xc, y, 1, 2, d); gfx_rect(g, (int)e.xd, y, 1, 2, d); } }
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
}
MS1_SZ void scene_bottom(struct gfx *g, const struct view *v) {   /* timbre, voice mode, ARP, SEQ, OVR */
  gfx_text(g, &gfont_small, 3, 224, v->timbre, C_TXT, GA_LEFT); gfx_text(g, &gfont_small, 28, 224, v->voice, C_TXT, GA_LEFT);
  gfx_text(g, &gfont_small, 79, 224, "ARP", v->arp_on ? C_GREEN : C_DIM, GA_LEFT); gfx_text(g, &gfont_small, 110, 224, "SEQ", v->seq_on ? C_GREEN : C_DIM, GA_LEFT); gfx_text(g, &gfont_small, 141, 224, "PAT", v->pat_on == 2 ? C_RED : v->pat_on ? C_GREEN : C_DIM, GA_LEFT);   /* the three centred under the page name (SEQ at x = 120) */
  gfx_text(g, &gfont_small, 237, 224, v->oct, C_TXT, GA_RIGHT);
}
MS1_SZ void scene_bars4(struct gfx *g, const struct view *v) {   /* the four parameters across the bottom */
  static const int cx[4] = {31, 90, 150, 209};
  for (int i = 0; i < 4; i++) {
    const struct knobview *k = &v->k[i]; if (!k->label) continue; const int bw = 49, bx = cx[i] - bw / 2, by = 192;
    gfx_text(g, &gfont_small, cx[i], 161, k->label, C_TXT, GA_CENTER);
    gfx_text(g, &gfont_small, cx[i], 176, k->text, C_NUM, GA_CENTER);
    gfx_frame(g, bx, by, bw, 7, C_TXT); const int iw = bw - 4;
    if (k->bipolar) { const int mid = bx + bw / 2, e = bx + 2 + (int)(k->v * (float)iw); if (e > mid) gfx_rect(g, mid, by + 2, e - mid, 3, C_NUM); else if (e < mid) gfx_rect(g, e, by + 2, mid - e, 3, C_NUM); gfx_rect(g, mid, by + 1, 1, 5, C_NUM); }
    else gfx_rect(g, bx + 2, by + 2, (int)(k->v * (float)iw), 3, C_NUM);
  }
}
MS1_SZ static void scene_graph(struct gfx *g, const struct view *v) {
  gfx_clear(g, C_BG);
  scene_top(g, v);
  const uint16_t grid = RGB(70, 70, 70);
  gfx_frame(g, GX, GY, GW, GH + 1, grid);
  for (int i = 1; i < 4; i++) gfx_rect(g, GX + GW * i / 4, GY, 1, GH, grid);
  for (int i = 1; i < 4; i++) gfx_rect(g, GX, GY + GH * i / 4, GW, 1, i == 2 && v->graph >= 3 ? RGB(110, 110, 110) : grid);
  if (v->graph == 1) {
    curve_points(v, v->fegi != 0);
    if (v->fegi) curve(g, 1, RGB(0, 110, 120), 1.2f, 1);
    curve(g, 0, C_NUM, 2.0f, 0);
  } else if (v->graph == 2) plot_env(g, v);
  else if (v->graph == 3) plot_lfo(g, v);
  else if (v->graph == 4) plot_eq(g, v);
  scene_bars4(g, v);
  scene_frame(g, v);
  scene_bottom(g, v);
}

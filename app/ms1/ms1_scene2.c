/* Custom screens: list pages (GLO system, GLOBAL tail, SAVE manage), the step editor and the name editor.  Same frame as every other page. */
#include "ms1_scene.h"
#include "ms1_math.h"
#define C_BG RGB(0, 0, 0)
#define C_TXT RGB(255, 255, 255)
#define C_NUM RGB(0, 255, 255)
#define C_AMB RGB(255, 165, 0)
#define C_GREY RGB(175, 175, 175)
#define C_SEL RGB(0, 70, 90)

static void rows(struct gfx *g, const struct view *v, int y0, int step) {
  for (int i = 0; i < v->nrows && i < 7; i++) {
    const int y = y0 + i * step;
    gfx_text(g, &gfont_large, 10, y, v->rows[i].label, C_TXT, GA_LEFT);
    gfx_text(g, &gfont_large, 230, y, v->rows[i].val, v->rows[i].col ? v->rows[i].col : C_NUM, GA_RIGHT);
  }
}
static void steps(struct gfx *g, const struct view *v) {
  const uint16_t grid = RGB(70, 70, 70), mid = RGB(110, 110, 110);
  const int x0 = 8, w = 14, cy = 104;
  gfx_frame(g, x0, 54, 16 * w, 101, grid);
  gfx_rect(g, x0, cy, 16 * w, 1, mid);
  for (int i = 0; i < 16; i++) {
    const int x = x0 + i * w, h = (int)v->sv[i] * 45 / 63;
    if (i == v->sstep) gfx_rect(g, x, 55, w, 99, C_SEL);
    if (h > 0) gfx_rect(g, x + 2, cy - h, w - 4, h, i == v->sstep ? C_NUM : RGB(0, 170, 170));
    else if (h < 0) gfx_rect(g, x + 2, cy + 1, w - 4, -h, i == v->sstep ? C_NUM : RGB(0, 170, 170));
    else gfx_rect(g, x + 3, cy - 1, w - 6, 3, i == v->sstep ? C_NUM : RGB(0, 170, 170));
    if (i == v->splay) gfx_rect(g, x + 1, 56, w - 2, 3, RGB(0, 255, 0));   /* playing step marker */
  }
}
/* Pattern roll: 16 columns x 24 rows (two octaves, 4 px each) in the same box as the step editor.  Rows are black-key shaded, an octave line every 12. */
static void roll(struct gfx *g, const struct view *v) {
  const uint16_t grid = RGB(70, 70, 70), faint = RGB(32, 38, 40), key = RGB(14, 18, 20), off = RGB(18, 18, 18);
  const int x0 = 8, w = 14, y0 = 55, rh = 4;
  static const uint8_t blk[12] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0};   /* C C# D D# E F F# G G# A A# B */
  for (int r = 0; r < 24; r++) {
    const int n = 23 - r;
    if (blk[n % 12]) gfx_rect(g, x0, y0 + r * rh, 16 * w, rh, key);
    if (n % 12 == 0) gfx_rect(g, x0, y0 + r * rh + rh - 1, 16 * w, 1, grid);
  }
  for (int i = 0; i < 16; i++) {
    const int x = x0 + i * w;
    if (v->sv[i] == -2) gfx_rect(g, x, y0, w, 24 * rh, off);
    if (i == v->splay) gfx_rect(g, x, y0, w, 24 * rh, RGB(10, 60, 12));
    if (i) gfx_rect(g, x, y0, 1, 24 * rh, (i & 3) ? faint : grid);
    if (v->sv[i] >= 0) gfx_rect(g, x + 2, y0 + (23 - v->sv[i]) * rh, v->plen[i] * w - 3, rh - 1, (v->splay >= i && v->splay < i + v->plen[i]) ? RGB(0, 255, 0) : C_NUM);
  }
  gfx_frame(g, x0, 54, 16 * w, 101, RGB(90, 90, 90));
  gfx_frame(g, x0 + v->sstep * w, 55, w + 1, 99, C_TXT);   /* cursor */
}
static void name(struct gfx *g, const struct view *v) {
  const int cw = 18, x0 = 12;
  for (int i = 0; i < 12; i++) {
    const int x = x0 + i * cw;
    char c[2] = { v->edname[i] ? v->edname[i] : ' ', 0 };
    if (i == v->sel) gfx_rect(g, x, 62, cw - 1, 27, C_AMB);
    gfx_text(g, &gfont_large, x + cw / 2, 64, c, i == v->sel ? C_BG : C_TXT, GA_CENTER);
  }
  rows(g, v, 104, 24);
}
void scene_custom(struct gfx *g, const struct view *v) {
  gfx_clear(g, C_BG);
  scene_top(g, v);
  if (v->kind == 1) { rows(g, v, 56, 22); if (v->hint[0]) gfx_text(g, &gfont_small, 120, 185, v->hint, C_GREY, GA_CENTER); }
  else if (v->kind == 2) { steps(g, v); scene_bars4(g, v); }
  else if (v->kind == 4) { roll(g, v); scene_bars4(g, v); }
  else name(g, v);
  scene_frame(g, v);
  scene_bottom(g, v);
}

/* Power-up splash (about 1.5 s): a saw wave draws across the screen, then the "filter" closes and it smooths into a sine while the name fades in.
 * The wave does not scroll (the screen is sent in bands and a moving wave tears at the band edges).  Time based: the wave is computed once per 16 ms frame and every band of the frame is drawn from the same values. */
static uint16_t fadec(uint16_t c, int a) {   /* a: 0..256 */
  return (uint16_t)(((((c >> 11) & 31) * a >> 8) << 11) | ((((c >> 5) & 63) * a >> 8) << 5) | ((c & 31) * a >> 8));
}
void scene_splash(struct gfx *g, uint32_t ms, const char *ver) {
  enum { N = 41, X0 = 20, DX = 5, CY = 108, AMP = 50 };
  static int16_t yv[N]; static uint32_t fr = 0xFFFFFFFFu;
  const uint32_t f = ms / 16U;
  if (f != fr) {
    fr = f; const float t = (float)ms;
    float c = (t - 350.f) * (1.f / 650.f); c = c < 0.f ? 0.f : (c > 1.f ? 1.f : c); c = c * c * (3.f - 2.f * c);
    const float a = ms1_expf(-3.2f * c), ph = 0.9f, gain = (float)AMP * (0.5556f + 0.4444f * c);
    for (int i = 0; i < N; i++) {
      const float th = (float)i * (6.28318531f * 2.f / (float)(N - 1)) - ph;
      float s = 0.f, ak = 1.f;
      for (int k = 1; k <= 9; k++) { s += ak * ms1_sinf((float)k * th) / (float)k; ak *= a; }
      yv[i] = (int16_t)(CY - (int)(s * gain));
    }
  }
  const int fade = ms > MS1_SPLASH_MS - 150U ? (int)((MS1_SPLASH_MS > ms ? MS1_SPLASH_MS - ms : 0U) * 256U / 150U) : 256;
  int ta = ((int)ms - 250) * 256 / 450; ta = ta < 0 ? 0 : (ta > 256 ? 256 : ta); ta = ta * fade >> 8;
  int vis = (int)(ms * (uint32_t)N / 500U); vis = vis > N ? N : vis;
  gfx_clear(g, C_BG);
  gfx_rect(g, X0, CY, (N - 1) * DX + 1, 1, fadec(RGB(60, 60, 60), fade));
  for (int i = 0; i + 1 < vis; i++) gfx_line(g, (float)(X0 + i * DX), (float)yv[i], (float)(X0 + (i + 1) * DX), (float)yv[i + 1], 6.f, fadec(RGB(0, 55, 62), fade));
  for (int i = 0; i + 1 < vis; i++) gfx_line(g, (float)(X0 + i * DX), (float)yv[i], (float)(X0 + (i + 1) * DX), (float)yv[i + 1], 2.4f, fadec(C_NUM, fade));
  if (vis > 0 && vis < N) gfx_disc(g, (float)(X0 + (vis - 1) * DX), (float)yv[vis - 1], 3.5f, C_TXT);
  gfx_text(g, &gfont_large, 120, 16, "FM-2000", fadec(C_TXT, ta), GA_CENTER);
  gfx_text(g, &gfont_small, 120, 190, "VIRTUAL ANALOG", fadec(C_GREY, ta), GA_CENTER);
  gfx_text(g, &gfont_small, 120, 212, ver, fadec(RGB(110, 110, 110), ta), GA_CENTER);
}

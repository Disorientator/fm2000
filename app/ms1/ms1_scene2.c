/* Custom screens: list pages (GLO system, GLOBAL tail, SAVE manage), the step editor and the name editor.  Same frame as every other page. */
#include "ms1_scene.h"
#include "ms1_math.h"
#include "ms1_size.h"
#define C_BG RGB(0, 0, 0)
#define C_TXT RGB(255, 255, 255)
#define C_NUM ACC(255)
#define C_AMB RGB(255, 165, 0)
#define C_GREY RGB(175, 175, 175)
#define C_SEL ACC(70)

MS1_SZ static void rows(struct gfx *g, const struct view *v, int y0, int step) {
  for (int i = 0; i < v->nrows && i < 7; i++) {
    const int y = y0 + i * step;
    gfx_text(g, &gfont_large, 10, y, v->rows[i].label, C_TXT, GA_LEFT);
    gfx_text(g, &gfont_large, 230, y, v->rows[i].val, v->rows[i].col ? v->rows[i].col : C_NUM, GA_RIGHT);
  }
}
MS1_SZ static void steps(struct gfx *g, const struct view *v) {
  const uint16_t grid = RGB(70, 70, 70), mid = RGB(110, 110, 110);
  const int x0 = 8, w = 14, cy = 104;
  gfx_frame(g, x0, 54, 16 * w, 101, grid);
  gfx_rect(g, x0, cy, 16 * w, 1, mid);
  for (int i = 0; i < 16; i++) {
    const int x = x0 + i * w, h = (int)v->sv[i] * 45 / 63;
    if (i == v->sstep) gfx_rect(g, x, 55, w, 99, C_SEL);
    if (h > 0) gfx_rect(g, x + 2, cy - h, w - 4, h, i == v->sstep ? C_NUM : ACC(170));
    else if (h < 0) gfx_rect(g, x + 2, cy + 1, w - 4, -h, i == v->sstep ? C_NUM : ACC(170));
    else gfx_rect(g, x + 3, cy - 1, w - 6, 3, i == v->sstep ? C_NUM : ACC(170));
    if (i == v->splay) gfx_rect(g, x + 1, 56, w - 2, 3, RGB(0, 255, 0));   /* playing step marker */
  }
}
/* Pattern roll: 16 columns x 24 rows (two octaves, 4 px each) in the same box as the step editor.  Rows are black-key shaded, an octave line every 12. */
MS1_SZ static void roll(struct gfx *g, const struct view *v) {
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
    if (v->sv[i] >= 0) {   /* the bar is shifted by the nudge (up to +-7 px) and cut at the edges of the roll; a long note runs on to the page edge */
      int bx = x + 2 + v->poff[i] * w / 8, ex = x + 2 + (int)v->plen[i] * w - 3 + v->poff[i] * w / 8;
      if (bx < x0 + 1) bx = x0 + 1;
      if (ex > x0 + 16 * w - 1) ex = x0 + 16 * w - 1;
      if (ex > bx) gfx_rect(g, bx, y0 + (23 - v->sv[i]) * rh, ex - bx, rh - 1, (v->splay >= i && v->splay < i + v->plen[i]) ? RGB(0, 255, 0) : C_NUM);
    }
  }
  gfx_frame(g, x0, 54, 16 * w, 101, RGB(90, 90, 90));
  if (v->sstep >= 0) gfx_frame(g, x0 + v->sstep * w, 55, w + 1, 99, C_TXT);   /* cursor (not on this page: none) */
}
/* Song: the entries of the chain as eight tiles (two rows of four) in the box of the roll.  pv[j] = "P3", pv[8 + j] = "x2" / "2/4" while it plays, sv = -2 beyond the song length, sel = cursor tile, splay = tile playing,
   phl = number of the first tile - 1. */
MS1_SZ static void songlist(struct gfx *g, const struct view *v) {
  for (int i = 0; i < 8; i++) {
    const int x = 8 + (i & 3) * 57, y = 54 + (i >> 2) * 52, w = 53, h = 48, dim = v->sv[i] == -2, pl = i == v->splay;
    char n[4]; const int e = v->phl + i + 1; n[0] = (char)('0' + e / 10); n[1] = (char)('0' + e % 10); n[2] = 0;
    gfx_rect(g, x, y, w, h, pl ? RGB(6, 52, 14) : dim ? C_BG : ACC(40));
    gfx_frame(g, x, y, w, h, pl ? RGB(0, 255, 0) : dim ? RGB(45, 45, 45) : ACC(110));
    if (i == v->sel) gfx_frame(g, x - 2, y - 2, w + 4, h + 4, C_NUM);
    gfx_text(g, &gfont_small, x + 4, y + 2, n, dim ? RGB(70, 70, 70) : RGB(130, 136, 140), GA_LEFT);
    if (!dim) { gfx_text(g, &gfont_large, x + w / 2, y + 13, v->pv[i], C_TXT, GA_CENTER); gfx_text(g, &gfont_small, x + w / 2, y + 34, v->pv[8 + i], pl ? RGB(0, 255, 0) : C_NUM, GA_CENTER); }
  }
}
MS1_SZ static void name(struct gfx *g, const struct view *v) {
  const int cw = 18, x0 = 12;
  for (int i = 0; i < 12; i++) {
    const int x = x0 + i * cw;
    char c[2] = { v->edname[i] ? v->edname[i] : ' ', 0 };
    if (i == v->sel) gfx_rect(g, x, 62, cw - 1, 27, C_AMB);
    gfx_text(g, &gfont_large, x + cw / 2, 64, c, i == v->sel ? C_BG : C_TXT, GA_CENTER);
  }
  rows(g, v, 104, 24);
}
/* Signal path (kind 5): the whole 240x240 screen, two screens chosen with ALGORITHM (v->sel 0 audio path, 1 modulation).  Text slots are described in ms1_ui.c (gfx_path). */
#define C_BOX ACC(200)
#define C_OFF RGB(100, 104, 108)
#define C_HL RGB(255, 128, 0)
MS1_SZ static void pbox(struct gfx *g, int x, int y, int w, int h, int st, const char *title) {   /* st 0 normal, 1 highlighted (orange, thicker), 2 greyed */
  const uint16_t c = st == 1 ? C_HL : st == 2 ? C_OFF : C_BOX; const int t = st == 1 ? 3 : 2;
  for (int i = 0; i < t; i++) gfx_frame(g, x + i, y + i, w - 2 * i, h - 2 * i, c);
  gfx_text(g, &gfont_small, x + w / 2, y + 2, title, st == 2 ? C_OFF : C_TXT, GA_CENTER);
}
MS1_SZ static void prow(struct gfx *g, int x, int w, int y, const char *label, const char *val, int st) {   /* label left, value right */
  gfx_text(g, &gfont_small, x + 6, y, label, st == 2 ? C_OFF : C_TXT, GA_LEFT);
  gfx_text(g, &gfont_small, x + w - 6, y, val, st == 2 ? C_OFF : C_NUM, GA_RIGHT);
}
MS1_SZ static void pmid(struct gfx *g, int x, int w, int y, const char *val, int st) { gfx_text(g, &gfont_small, x + w / 2, y, val, st == 2 ? C_OFF : C_NUM, GA_CENTER); }
MS1_SZ static void parrow(struct gfx *g, int x0, int y0, int x1, int y1, uint16_t c) {   /* horizontal or vertical arrow */
  const int dx = x1 > x0 ? 1 : x1 < x0 ? -1 : 0, dy = y1 > y0 ? 1 : y1 < y0 ? -1 : 0;
  gfx_line(g, (float)x0, (float)y0, (float)x1, (float)y1, 1.5f, c);
  gfx_line(g, (float)x1, (float)y1, (float)(x1 - 4 * dx - 3 * dy), (float)(y1 - 4 * dy + 3 * dx), 1.5f, c);
  gfx_line(g, (float)x1, (float)y1, (float)(x1 - 4 * dx + 3 * dy), (float)(y1 - 4 * dy - 3 * dx), 1.5f, c);
}
struct pbx { uint8_t x, y, w, h; const char *t; };            /* a block: frame and title */
struct prw { uint8_t b, y, a, v; const char *lab; };            /* a row in block b: left text = lab, else slot a (PRW_NONE: none, PRW_MID: only the value, centred); right text = slot v */
struct par { uint8_t x0, y0, x1, y1, b; };                      /* an arrow, greyed with block b (0xFF: never) */
#define PRW_NONE 0xFF
#define PRW_MID 0xFE
static const struct pbx pbx0[9] = {{4, 4, 66, 50, "OSC 1"}, {4, 58, 66, 50, "OSC 2"}, {4, 112, 66, 34, "NOISE"}, {78, 4, 40, 146, "MIX"}, {131, 4, 102, 76, "FILTER"}, {131, 90, 102, 62, "AMP"}, {150, 162, 83, 50, "MOD FX"}, {70, 162, 72, 50, "DELAY"}, {4, 162, 60, 50, "EQ"}};
static const struct prw prw0[20] = {{0, 23, 0, 1, 0}, {0, 37, PRW_NONE, 2, "Lvl"}, {1, 77, 3, 4, 0}, {1, 91, PRW_NONE, 5, "Lvl"}, {2, 131, PRW_NONE, 6, "Lvl"}, {3, 23, PRW_MID, 7, 0}, {3, 37, PRW_MID, 8, 0},
  {4, 21, PRW_MID, 9, 0}, {4, 35, PRW_NONE, 10, "Cut"}, {4, 49, PRW_NONE, 11, "Res"}, {4, 63, PRW_NONE, 12, "EG"}, {5, 109, PRW_NONE, 13, "Level"}, {5, 123, PRW_NONE, 14, "Pan"}, {5, 137, PRW_NONE, 15, "Dist"},
  {6, 181, PRW_MID, 16, 0}, {6, 195, PRW_NONE, 17, "Dep"}, {7, 181, PRW_NONE, 18, "Time"}, {7, 195, PRW_NONE, 19, "Fb"}, {8, 181, PRW_NONE, 20, "Hi"}, {8, 195, PRW_NONE, 21, "Lo"}};
static const struct par par0[8] = {{70, 29, 78, 29, 0xFF}, {70, 83, 78, 83, 0xFF}, {70, 129, 78, 129, 2}, {118, 40, 131, 40, 0xFF}, {182, 80, 182, 90, 0xFF}, {193, 152, 193, 162, 0xFF}, {150, 187, 142, 187, 0xFF}, {70, 187, 64, 187, 8}};
static const struct pbx pbx1[5] = {{4, 4, 112, 56, "LFO 1"}, {122, 4, 110, 56, "LFO 2"}, {4, 66, 112, 56, "FILTER EG"}, {122, 66, 110, 56, "AMP EG"}, {4, 128, 228, 86, "VIRTUAL PATCHES"}};
static const struct prw prw1[8] = {{0, 23, 0, 1, 0}, {0, 37, PRW_NONE, 2, "Key sync"}, {1, 23, 3, 4, 0}, {1, 37, PRW_NONE, 5, "Key sync"}, {2, 85, 6, 7, 0}, {2, 99, 8, PRW_NONE, 0}, {3, 85, 9, 10, 0}, {3, 99, 11, PRW_NONE, 0}};
MS1_SZ static void path(struct gfx *g, const struct view *v) {
  const char (*s)[12] = (const char (*)[12])v->pv;
  const struct pbx *bx = v->sel ? pbx1 : pbx0; const struct prw *rw = v->sel ? prw1 : prw0; const struct par *ar = par0;
  unsigned nb = v->sel ? 5U : 9U, nr = v->sel ? 8U : 20U, na = v->sel ? 0U : 8U;
  gfx_clear(g, C_BG);
  for (unsigned i = 0; i < nb; i++) { const unsigned st = (v->pen >> i) & 1U ? 2U : (v->phl == (int)i ? 1U : 0U); pbox(g, bx[i].x, bx[i].y, bx[i].w, bx[i].h, (int)st, bx[i].t); }
  for (unsigned i = 0; i < nr; i++) {
    const struct prw *r = &rw[i]; const struct pbx *b = &bx[r->b]; const int st = (v->pen >> r->b) & 1U ? 2 : 0;
    if (r->a == PRW_MID) pmid(g, b->x, b->w, r->y, s[r->v], st);
    else prow(g, b->x, b->w, r->y, r->lab ? r->lab : s[r->a], r->v == PRW_NONE ? "" : s[r->v], st);
  }
  for (unsigned i = 0; i < na; i++) parrow(g, ar[i].x0, ar[i].y0, ar[i].x1, ar[i].y1, ar[i].b != 0xFF && ((v->pen >> ar[i].b) & 1U) ? C_OFF : C_BOX);
  if (!v->sel) {
    gfx_text(g, &gfont_small, 126, 222, "MOD", C_OFF, GA_CENTER);
    gfx_line(g, 96.f, 227.f, 100.f, 231.f, 1.5f, C_OFF); gfx_line(g, 100.f, 231.f, 104.f, 227.f, 1.5f, C_OFF);   /* down chevron */
  } else {
    for (int i = 0; i < 4; i++) {
      const int y = 147 + i * 14, off = (int)((v->pen >> (8 + i)) & 1U) ? 2 : 0;
      char n[2] = { (char)('1' + i), 0 };
      gfx_text(g, &gfont_small, 12, y, n, off ? C_OFF : C_TXT, GA_LEFT);
      gfx_text(g, &gfont_small, 30, y, s[12 + i], off ? C_OFF : C_TXT, GA_LEFT);
      gfx_text(g, &gfont_small, 226, y, s[16 + i], off ? C_OFF : C_NUM, GA_RIGHT);
    }
    gfx_text(g, &gfont_small, 128, 222, "AUDIO", C_OFF, GA_CENTER);
    gfx_line(g, 96.f, 231.f, 100.f, 227.f, 1.5f, C_OFF); gfx_line(g, 100.f, 227.f, 104.f, 231.f, 1.5f, C_OFF);   /* up chevron */
  }
}
MS1_SZ void scene_custom(struct gfx *g, const struct view *v) {
  if (v->kind == 5) { path(g, v); return; }
  gfx_clear(g, C_BG);
  scene_top(g, v);
  if (v->kind == 1) { rows(g, v, 56, 22); if (v->hint[0]) gfx_text(g, &gfont_small, 120, 185, v->hint, C_GREY, GA_CENTER); }
  else if (v->kind == 2) { steps(g, v); scene_bars4(g, v); }
  else if (v->kind == 4) { roll(g, v); scene_bars4(g, v); }
  else if (v->kind == 6) { songlist(g, v); scene_bars4(g, v); }
  else name(g, v);
  scene_frame(g, v);
  scene_bottom(g, v);
}

/* Power-up splash (about 1.5 s): a saw wave draws across the screen, then the "filter" closes and it smooths into a sine while the name fades in.
 * The wave does not scroll (the screen is sent in bands and a moving wave tears at the band edges).  Time based: the wave is computed once per 16 ms frame and every band of the frame is drawn from the same values. */
MS1_SZ static uint16_t fadec(uint16_t c, int a) {   /* a: 0..256 */
  return (uint16_t)(((((c >> 11) & 31) * a >> 8) << 11) | ((((c >> 5) & 63) * a >> 8) << 5) | ((c & 31) * a >> 8));
}
MS1_SZ void scene_splash(struct gfx *g, uint32_t ms, const char *ver) {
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
  for (int i = 0; i + 1 < vis; i++) gfx_line(g, (float)(X0 + i * DX), (float)yv[i], (float)(X0 + (i + 1) * DX), (float)yv[i + 1], 6.f, fadec(ACC(55), fade));
  for (int i = 0; i + 1 < vis; i++) gfx_line(g, (float)(X0 + i * DX), (float)yv[i], (float)(X0 + (i + 1) * DX), (float)yv[i + 1], 2.4f, fadec(C_NUM, fade));
  if (vis > 0 && vis < N) gfx_disc(g, (float)(X0 + (vis - 1) * DX), (float)yv[vis - 1], 3.5f, C_TXT);
  gfx_text(g, &gfont_large, 120, 16, "FM-2000", fadec(C_TXT, ta), GA_CENTER);
  gfx_text(g, &gfont_small, 120, 190, "VIRTUAL ANALOG", fadec(C_GREY, ta), GA_CENTER);
  gfx_text(g, &gfont_small, 120, 212, ver, fadec(RGB(110, 110, 110), ta), GA_CENTER);
}

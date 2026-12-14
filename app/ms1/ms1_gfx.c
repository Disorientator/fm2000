#define MS1_GFONT_DEFINE   /* the one place the font tables are defined */
#include "ms1_gfx.h"
#include "ms1_size.h"
/* libm-free helpers (the firmware has no libm) */
MS1_SZ static inline float gfloorf(float x) { int i = (int)x; return (float)(i > x ? i - 1 : i); }
MS1_SZ static inline float gceilf(float x) { int i = (int)x; return (float)(i < x ? i + 1 : i); }
MS1_SZ static inline float gabsf(float x) { return x < 0.f ? -x : x; }
MS1_SZ static inline float gsqrtf(float x) {
  if (x <= 0.f) return 0.f;
  union { float f; uint32_t u; } c; c.f = x; c.u = 0x1FBD1DF5u + (c.u >> 1);   /* initial guess */
  float y = c.f; y = 0.5f * (y + x / y); y = 0.5f * (y + x / y); return y; }
MS1_SZ static inline float gatan2f(float y, float x) {   /* radians, error < 0.005 */
  const float ax = gabsf(x), ay = gabsf(y), mx = ax > ay ? ax : ay, mn = ax > ay ? ay : ax;
  if (mx == 0.f) return 0.f;
  const float a = mn / mx, s = a * a, r0 = ((-0.0464964749f * s + 0.15931422f) * s - 0.327622764f) * s * a + a;
  float r = ax > ay ? r0 : 1.57079633f - r0; if (x < 0.f) r = 3.14159265f - r; return y < 0.f ? -r : r; }
#define floorf gfloorf
#define ceilf gceilf
#define fabsf gabsf
#define sqrtf gsqrtf
#define atan2f gatan2f

MS1_SZ static inline uint16_t blend(uint16_t d, uint16_t s, unsigned a) {   /* a 0..255 */
  if (a >= 250) return s;
  if (a < 4) return d;
  const unsigned dr = (d >> 11) & 31, dg = (d >> 5) & 63, db = d & 31, sr = (s >> 11) & 31, sg = (s >> 5) & 63, sb = s & 31, ia = 255 - a;
  return (uint16_t)((((dr * ia + sr * a) / 255) << 11) | (((dg * ia + sg * a) / 255) << 5) | ((db * ia + sb * a) / 255));
}
MS1_SZ static inline void put(struct gfx *g, int x, int y, uint16_t c, unsigned a) {
  if (x < 0 || x >= g->w || y < g->y0 || y >= g->y0 + g->h) return;
  uint16_t *p = &g->px[(y - g->y0) * g->w + x]; *p = blend(*p, c, a);
}
MS1_SZ void gfx_clear(struct gfx *g, uint16_t c) { for (int i = 0; i < g->w * g->h; i++) g->px[i] = c; }
MS1_SZ void gfx_rect(struct gfx *g, int x, int y, int w, int h, uint16_t c) {
  int ya = y < g->y0 ? g->y0 : y, yb = y + h > g->y0 + g->h ? g->y0 + g->h : y + h, xa = x < 0 ? 0 : x, xb = x + w > g->w ? g->w : x + w;
  for (int j = ya; j < yb; j++) for (int i = xa; i < xb; i++) g->px[(j - g->y0) * g->w + i] = c;
}
MS1_SZ void gfx_frame(struct gfx *g, int x, int y, int w, int h, uint16_t c) {
  gfx_rect(g, x, y, w, 1, c); gfx_rect(g, x, y + h - 1, w, 1, c); gfx_rect(g, x, y, 1, h, c); gfx_rect(g, x + w - 1, y, 1, h, c);
}
/* coverage of a pixel centre at distance d from an edge: 1 inside, 0 outside, linear over one pixel */
MS1_SZ static inline unsigned cov(float edge) { if (edge >= 0.5f) return 255; if (edge <= -0.5f) return 0; return (unsigned)((edge + 0.5f) * 255.f); }
MS1_SZ void gfx_disc(struct gfx *g, float cx, float cy, float r, uint16_t c) {
  int ya = (int)floorf(cy - r - 1), yb = (int)ceilf(cy + r + 1);
  if (yb < g->y0 || ya >= g->y0 + g->h) return;
  for (int y = ya; y <= yb; y++) { if (y < g->y0 || y >= g->y0 + g->h) continue;
    for (int x = (int)floorf(cx - r - 1); x <= (int)ceilf(cx + r + 1); x++) {
      const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy; put(g, x, y, c, cov(r - sqrtf(dx * dx + dy * dy))); } }
}
MS1_SZ void gfx_ring(struct gfx *g, float cx, float cy, float r, float t, uint16_t c) {
  int ya = (int)floorf(cy - r - t), yb = (int)ceilf(cy + r + t);
  if (yb < g->y0 || ya >= g->y0 + g->h) return;
  for (int y = ya; y <= yb; y++) { if (y < g->y0 || y >= g->y0 + g->h) continue;
    for (int x = (int)floorf(cx - r - t); x <= (int)ceilf(cx + r + t); x++) {
      const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
      put(g, x, y, c, cov(t * 0.5f - fabsf(d - r))); } }
}
MS1_SZ void gfx_arc(struct gfx *g, float cx, float cy, float r, float t, float a0, float a1, uint16_t c) {
  int ya = (int)floorf(cy - r - t), yb = (int)ceilf(cy + r + t);
  if (yb < g->y0 || ya >= g->y0 + g->h || a1 <= a0) return;
  for (int y = ya; y <= yb; y++) { if (y < g->y0 || y >= g->y0 + g->h) continue;
    for (int x = (int)floorf(cx - r - t); x <= (int)ceilf(cx + r + t); x++) {
      const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
      float ang = atan2f(dx, -dy) * 57.29578f; if (ang < a0 - 90.f) ang += 360.f;   /* 0 = up, clockwise */
      float e = t * 0.5f - fabsf(d - r);
      /* angular edges (in pixels along the arc) */
      const float s0 = (ang - a0) * 0.017453f * d, s1 = (a1 - ang) * 0.017453f * d; float se = s0 < s1 ? s0 : s1; if (se < e) e = se;
      put(g, x, y, c, cov(e)); } }
}
MS1_SZ void gfx_line(struct gfx *g, float x0, float y0, float x1, float y1, float w, uint16_t c) {
  float minx = x0 < x1 ? x0 : x1, maxx = x0 > x1 ? x0 : x1, miny = y0 < y1 ? y0 : y1, maxy = y0 > y1 ? y0 : y1;
  if (maxy + w < (float)g->y0 || miny - w >= (float)(g->y0 + g->h)) return;
  const float vx = x1 - x0, vy = y1 - y0, l2 = vx * vx + vy * vy;
  for (int y = (int)floorf(miny - w); y <= (int)ceilf(maxy + w); y++) { if (y < g->y0 || y >= g->y0 + g->h) continue;
    for (int x = (int)floorf(minx - w); x <= (int)ceilf(maxx + w); x++) {
      const float px = (float)x + 0.5f - x0, py = (float)y + 0.5f - y0;
      float t = l2 > 0.f ? (px * vx + py * vy) / l2 : 0.f; t = t < 0.f ? 0.f : t > 1.f ? 1.f : t;
      const float dx = px - t * vx, dy = py - t * vy; put(g, x, y, c, cov(w * 0.5f - sqrtf(dx * dx + dy * dy))); } }
}
MS1_SZ void gfx_knob_body(struct gfx *g, float cx, float cy, float r) {
  gfx_disc(g, cx, cy, r, RGB(24, 24, 24));                    /* dark outline */
  gfx_disc(g, cx, cy, r - 0.8f, RGB(235, 235, 235));          /* light rim */
  const int ya = (int)floorf(cy - r), yb = (int)ceilf(cy + r);
  if (yb < g->y0 || ya >= g->y0 + g->h) return;
  const float ri = r - 2.2f;
  for (int y = ya; y <= yb; y++) { if (y < g->y0 || y >= g->y0 + g->h) continue;
    const float k = ((float)y + 0.5f - (cy - ri)) / (2.f * ri);                       /* 0 top .. 1 bottom */
    const int v = 150 - (int)(70.f * (k < 0.f ? 0.f : k > 1.f ? 1.f : k)), vv = v < 70 ? 70 : v;   /* lighter on top */
    for (int x = (int)floorf(cx - ri - 1); x <= (int)ceilf(cx + ri + 1); x++) {
      const float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy; put(g, x, y, RGB(vv, vv, vv), cov(ri - sqrtf(dx * dx + dy * dy))); } }
}
MS1_SZ int gfx_text_width(const struct gfont *f, const char *s) { int w = 0; for (; *s; s++) if (*s >= 32 && *s < 127) w += f->g[*s - 32].adv; return w; }
MS1_SZ void gfx_text(struct gfx *g, const struct gfont *f, int x, int y, const char *s, uint16_t c, int align) {
  const int tw = gfx_text_width(f, s); if (align == GA_CENTER) x -= tw / 2; else if (align == GA_RIGHT) x -= tw;
  if (y + f->height < g->y0 || y >= g->y0 + g->h) return;
  const unsigned bpp = f->bpp, mask = (1U << bpp) - 1U, mul = 255U / mask;
  for (; *s; s++) { if (*s < 32 || *s > 126) continue;
    const struct gglyph *gl = &f->g[*s - 32]; const unsigned o0 = f->off[*s - 32]; const uint8_t *b0 = f->bits;
    for (int j = 0; j < gl->h; j++) for (int i = 0; i < gl->w; i++) { const unsigned ix = o0 + (unsigned)(j * gl->w + i), a = (unsigned)((b0[(ix * bpp) >> 3] >> ((ix * bpp) & 7U)) & mask) * mul; if (a) put(g, x + gl->ox + i, y + f->ascent + gl->oy + j, c, a); }
    x += gl->adv; }
}

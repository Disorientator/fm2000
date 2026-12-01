/* MS-1 graphics: anti-aliased primitives drawn into a horizontal band of the 240x240 screen (RGB565).  Every call draws only the rows of the band
 * it covers, so a whole scene can be replayed once per 16-row band without a frame buffer. */
#ifndef MS1_GFX_H
#define MS1_GFX_H
#include <stdint.h>
#include "ms1_gfont.h"
struct gfx { uint16_t *px; int w, y0, h; };            /* band: rows y0 .. y0+h-1 of the screen, w pixels wide */
#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
enum { GA_LEFT, GA_CENTER, GA_RIGHT };
void gfx_clear(struct gfx *g, uint16_t c);
void gfx_rect(struct gfx *g, int x, int y, int w, int h, uint16_t c);
void gfx_frame(struct gfx *g, int x, int y, int w, int h, uint16_t c);                         /* 1 px outline */
void gfx_disc(struct gfx *g, float cx, float cy, float r, uint16_t c);                          /* anti-aliased filled circle */
void gfx_ring(struct gfx *g, float cx, float cy, float r, float thick, uint16_t c);            /* anti-aliased ring */
void gfx_arc(struct gfx *g, float cx, float cy, float r, float thick, float a0, float a1, uint16_t c);   /* angles in degrees, 0 = up, clockwise */
void gfx_line(struct gfx *g, float x0, float y0, float x1, float y1, float width, uint16_t c);  /* anti-aliased segment */
void gfx_knob_body(struct gfx *g, float cx, float cy, float r);                                 /* shaded disc with a rim */
int  gfx_text_width(const struct gfont *f, const char *s);
void gfx_text(struct gfx *g, const struct gfont *f, int x, int y, const char *s, uint16_t c, int align);   /* y = top of the text line */
#endif

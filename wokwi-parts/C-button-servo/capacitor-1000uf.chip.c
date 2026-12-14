// 1000 uF electrolytic capacitor
// Wokwi custom chip
//
// Put one across the servo 5 V bus, close to the servos:
// when a servo starts moving it gulps current for a moment, and the
// capacitor supplies that burst so the 5 V doesn't dip.
//
// Wokwi doesn't simulate current, so this part can't show the dip. What it
// does check is how it's wired, the way a real one would care:
//
// Pins
//   POS    the + leg (longer leg; red wire)
//   NEG    the - leg (marked with a stripe on the can; black wire)
//
// Display
//   the voltage across it, green when it's fine
//   "REV" in red when it's in backwards (NEG higher than POS): a real
//         electrolytic capacitor wired backwards can swell, leak or burst
//   "OVER" in red when the voltage is above its rating
//
// Attributes (diagram.json "attrs", optional)
//   rating   voltage rating, default 10 (the robot's part is 10 V or more)

#include "wokwi-api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

// ---- tiny 3x5 font, drawn at 2x (6x10 px per character) ----
static const char *GLYPHS = "0123456789.V-INOUTLWKF%RE+PSG ";
static const uint8_t FONT[][5] = {
  {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
  {7,4,7,1,7},{7,4,7,5,7},{7,1,1,2,2},{7,5,7,5,7},{7,5,7,1,7},
  {0,0,0,0,2},{5,5,5,5,2},{0,0,7,0,0},{7,2,2,2,7},{5,7,7,7,5},
  {2,5,5,5,2},{5,5,5,5,7},{7,2,2,2,2},{4,4,4,4,7},{5,5,7,7,5},
  {5,5,6,5,5},{7,4,6,4,4},{5,1,2,4,5},
  {6,5,6,5,5},{7,4,6,4,7},{0,2,7,2,0},
  {6,5,6,4,4},{7,4,7,1,7},{7,4,5,5,7},{0,0,0,0,0}
};
static int glyph_index(char c) {
  for (int i = 0; GLYPHS[i]; i++) if (GLYPHS[i] == c) return i;
  return 29;  // space
}
static void fill(uint32_t *px, uint32_t w, uint32_t h, int x0, int y0, int x1, int y1, uint32_t c) {
  for (int y = y0; y < y1; y++)
    for (int x = x0; x < x1; x++)
      if (x >= 0 && y >= 0 && x < (int)w && y < (int)h) px[y * w + x] = c;
}
static void text(uint32_t *px, uint32_t w, uint32_t h, int x, int y, const char *s, uint32_t c) {
  for (; *s; s++, x += 8) {
    const uint8_t *g = FONT[glyph_index(*s)];
    for (int r = 0; r < 5; r++)
      for (int b = 0; b < 3; b++)
        if (g[r] & (4 >> b)) fill(px, w, h, x + b * 2, y + r * 2, x + b * 2 + 2, y + r * 2 + 2, c);
  }
}
// "7.4V" (dec = 1) or "1.84V" (dec = 2) style, no printf needed
__attribute__((unused)) static void fmt_volts(char *out, float v, int dec) {
  if (v < 0) v = 0;
  int scale = dec == 2 ? 100 : 10;
  int units = (int)(v * scale + 0.5f);
  int whole = units / scale, frac = units % scale, n = 0;
  if (whole >= 10) out[n++] = '0' + whole / 10;
  out[n++] = '0' + whole % 10;
  out[n++] = '.';
  if (dec == 2) out[n++] = '0' + frac / 10;
  out[n++] = '0' + frac % 10;
  out[n++] = 'V';
  out[n] = 0;
}
#define RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))
static float fabsf_(float x) { return x < 0 ? -x : x; }

enum { ST_OK, ST_REV, ST_OVER };

typedef struct {
  pin_t pos, neg;
  float rating;
  float last_v;
  int last_state;
  buffer_t fb;
  uint32_t w, h;
  uint32_t *px;
} cap_t;

static void render(cap_t *s, float v, int st) {
  char buf[8];
  fill(s->px, s->w, s->h, 0, 0, s->w, s->h, RGB(30, 30, 34));
  if (st == ST_REV) {
    fill(s->px, s->w, s->h, 0, 0, s->w, 4, RGB(230, 60, 50));
    text(s->px, s->w, s->h, 12, 14, "REV", RGB(230, 60, 50));
  } else if (st == ST_OVER) {
    fill(s->px, s->w, s->h, 0, 0, s->w, 4, RGB(230, 60, 50));
    text(s->px, s->w, s->h, 8, 14, "OVER", RGB(230, 60, 50));
  } else {
    fill(s->px, s->w, s->h, 0, 0, s->w, 4, RGB(60, 200, 90));
    fmt_volts(buf, v, 1);
    text(s->px, s->w, s->h, 4, 14, buf, RGB(235, 235, 240));
  }
  buffer_write(s->fb, 0, (uint8_t *)s->px, s->w * s->h * 4);
}

static void update(cap_t *s, bool force) {
  float v = pin_adc_read(s->pos) - pin_adc_read(s->neg);
  int st = v < -0.5f ? ST_REV : v > s->rating ? ST_OVER : ST_OK;
  if (!force && st == s->last_state && fabsf_(v - s->last_v) < 0.05f) return;
  render(s, v, st);
  if (force || st != s->last_state) {
    if (st == ST_REV) printf("Capacitor: WIRED BACKWARDS (%.2f V). A real electrolytic can swell or burst.\n", v);
    else if (st == ST_OVER) printf("Capacitor: %.2f V is above its %.0f V rating!\n", v, s->rating);
    else printf("Capacitor: %.2f V across it, polarity OK\n", v);
  }
  s->last_v = v;
  s->last_state = st;
}

static void on_timer(void *user_data) { update((cap_t *)user_data, false); }

void chip_init(void) {
  cap_t *s = calloc(1, sizeof(cap_t));
  s->pos = pin_init("POS", ANALOG);
  s->neg = pin_init("NEG", ANALOG);
  s->rating = attr_read_float(attr_init_float("rating", 10.0f));
  s->last_state = -1;

  s->fb = framebuffer_init(&s->w, &s->h);
  s->px = malloc(s->w * s->h * 4);
  update(s, true);

  const timer_config_t cfg = { .callback = on_timer, .user_data = s };
  timer_t t = timer_init(&cfg);
  timer_start(t, 10000, true);
}

// Voltage divider (two resistors)
// Wokwi custom chip
//
// Wokwi's own resistors don't form analog voltage dividers, so this part
// stands in for two of them:
//
//   IN ---[ rTop ]---+---[ rBottom ]--- GND
//                    |
//                   OUT = IN x rBottom / (rTop + rBottom)
//
// Pins
//   IN     the voltage to measure (the battery)
//   GND    ground
//   OUT    the scaled-down voltage, safe for an ESP32 pin
//
// Attributes (diagram.json "attrs", optional)
//   rTop, rBottom   resistor values in ohms. Defaults 100000 and 33000:
//                   a typical battery divider, which divides by 4.03
//
// The display shows the output voltage.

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

typedef struct {
  pin_t in, out;
  float ratio;
  float last_out;
  buffer_t fb;
  uint32_t w, h;
  uint32_t *px;
} divider_t;

static void render(divider_t *s, float vout) {
  char buf[8];
  fill(s->px, s->w, s->h, 0, 0, s->w, s->h, RGB(30, 30, 34));
  text(s->px, s->w, s->h, 2, 3, "OUT", RGB(160, 160, 170));
  fmt_volts(buf, vout, 2);
  text(s->px, s->w, s->h, 2, 19, buf, RGB(120, 190, 255));
  buffer_write(s->fb, 0, (uint8_t *)s->px, s->w * s->h * 4);
}

static void update(divider_t *s, bool force) {
  float vout = pin_adc_read(s->in) * s->ratio;
  if (!force && fabsf_(vout - s->last_out) < 0.005f) return;
  pin_dac_write(s->out, vout);
  render(s, vout);
  s->last_out = vout;
}

static void on_timer(void *user_data) { update((divider_t *)user_data, false); }

static float fattr(const char *name, float def) { return attr_read_float(attr_init_float(name, def)); }

void chip_init(void) {
  divider_t *s = calloc(1, sizeof(divider_t));
  s->in = pin_init("IN", ANALOG);
  pin_init("GND", INPUT);
  s->out = pin_init("OUT", ANALOG);
  float rt = fattr("rTop", 100000.0f), rb = fattr("rBottom", 33000.0f);
  s->ratio = (rt + rb) > 0 ? rb / (rt + rb) : 0;
  printf("Divider: %.0f / %.0f ohms, OUT = IN / %.2f\n", rt, rb, s->ratio > 0 ? 1.0f / s->ratio : 0.0f);

  s->fb = framebuffer_init(&s->w, &s->h);
  s->px = malloc(s->w * s->h * 4);
  update(s, true);

  const timer_config_t cfg = { .callback = on_timer, .user_data = s };
  timer_t t = timer_init(&cfg);
  timer_start(t, 10000, true);
}

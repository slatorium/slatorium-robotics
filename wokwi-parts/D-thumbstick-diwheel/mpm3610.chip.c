// MPM3610 3.3 V buck regulator (Adafruit #4683)
// Wokwi custom chip
//
// Use it to take a 7.4 V battery straight down to the 3.3 V that runs
// an ESP32-S3 (its output goes to the board's 3V3 pin).
//
// Pins
//   VIN    input from the battery (rated 4.5-21 V)
//   GND    ground, shared by input and output
//   VOUT   regulated 3.3 V output
//
// Behaviour (from the MPM3610 datasheet)
//   VIN 4.5 V and up      VOUT holds at 3.3 V ("regulating")
//   VIN 3.9 to 4.5 V      below its rated input: still about 3.3 V here, but
//                         outside the datasheet's promise ("below rating")
//   VIN below 3.9 V       under-voltage lockout: VOUT is 0 V ("off")
//   VIN above 21 V        VOUT stays 3.3 V, but the display warns: over its rating
//
// Attributes (diagram.json "attrs", optional)
//   vout      regulated output voltage, default 3.3
//   vinMin    lowest rated input, default 4.5
//   uvlo      turn-on threshold, default 3.9
//
// The display shows input and output voltage. Green = regulating,
// amber = below rating, grey = off, red = over-voltage. Changes are also
// printed in the Chips Console.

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

enum { ST_OFF, ST_LOW, ST_OK, ST_OVER };
static const char *STATE_NAME[] = { "off: under-voltage lockout", "below its 4.5 V rated input", "regulating", "input above 21 V rating!" };

typedef struct {
  pin_t vin, vout;
  float set_v, vin_min, uvlo;
  float last_in, last_out;
  int last_state;
  buffer_t fb;
  uint32_t w, h;
  uint32_t *px;
} mpm_t;

static void render(mpm_t *s, float vin, float vout, int st) {
  const uint32_t col[] = { RGB(140, 140, 150), RGB(240, 170, 40), RGB(60, 200, 90), RGB(230, 60, 50) };
  char buf[8];
  fill(s->px, s->w, s->h, 0, 0, s->w, s->h, RGB(30, 30, 34));
  fill(s->px, s->w, s->h, 0, 0, 4, s->h, col[st]);  // status stripe
  text(s->px, s->w, s->h, 8, 3, "IN", RGB(160, 160, 170));
  fmt_volts(buf, vin, 1);
  text(s->px, s->w, s->h, 40, 3, buf, RGB(235, 235, 240));
  text(s->px, s->w, s->h, 8, 19, "OUT", RGB(160, 160, 170));
  fmt_volts(buf, vout, 1);
  text(s->px, s->w, s->h, 40, 19, buf, col[st]);
  buffer_write(s->fb, 0, (uint8_t *)s->px, s->w * s->h * 4);
}

static void update(mpm_t *s, bool force) {
  float vin = pin_adc_read(s->vin);
  float vout;
  int st;
  if (vin < s->uvlo) { vout = 0.0f; st = ST_OFF; }
  else if (vin < s->vin_min) { vout = vin - 0.3f < s->set_v ? vin - 0.3f : s->set_v; st = ST_LOW; }
  else { vout = s->set_v; st = vin > 21.0f ? ST_OVER : ST_OK; }

  if (!force && st == s->last_state && fabsf_(vin - s->last_in) < 0.02f) return;
  pin_dac_write(s->vout, vout);
  render(s, vin, vout, st);
  if (force || st != s->last_state || fabsf_(vout - s->last_out) >= 0.05f)
    printf("MPM3610: in %.2f V -> out %.2f V (%s)\n", vin, vout, STATE_NAME[st]);
  s->last_in = vin;
  s->last_out = vout;
  s->last_state = st;
}

static void on_timer(void *user_data) { update((mpm_t *)user_data, false); }

static float fattr(const char *name, float def) { return attr_read_float(attr_init_float(name, def)); }

void chip_init(void) {
  mpm_t *s = calloc(1, sizeof(mpm_t));
  s->vin = pin_init("VIN", ANALOG);
  pin_init("GND", INPUT);
  s->vout = pin_init("VOUT", ANALOG);
  s->set_v = fattr("vout", 3.3f);
  s->vin_min = fattr("vinMin", 4.5f);
  s->uvlo = fattr("uvlo", 3.9f);
  s->last_state = -1;

  s->fb = framebuffer_init(&s->w, &s->h);
  s->px = malloc(s->w * s->h * 4);
  update(s, true);

  const timer_config_t cfg = { .callback = on_timer, .user_data = s };
  timer_t t = timer_init(&cfg);
  timer_start(t, 10000, true);  // follow the input every 10 ms
}

// 2S Li-ion battery pack (7.4 V nominal)
// Wokwi custom chip
//
// Pins
//   VBAT   the pack's + terminal: outputs the pack voltage (0 V when switched off)
//   GND    the pack's - terminal
//
// Controls (click the chip while simulating)
//   voltage   pack voltage, 3.0 ... 8.4 V. Full = 8.4 V (4.2 V per cell),
//             nominal = 7.4 V, empty = about 6.0 V (3.0 V per cell).
//             Below 6.0 V a real pack is being damaged; the range goes
//             lower only so the regulator's limits can be explored.
//   switch    0 = off, 1 = on (like the robot's power switch)
//
// Attributes (diagram.json "attrs", optional)
//   voltage, switch   starting values (defaults 7.4 and 1)
//
// The display shows the voltage and a charge bar: green above 7.0 V,
// amber down to the robot's 6.4 V cutoff, red below it.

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

typedef struct {
  pin_t vbat;
  uint32_t a_volt, a_switch;
  float last_v;
  int last_on;
  buffer_t fb;
  uint32_t w, h;
  uint32_t *px;
} battery_t;

static void render(battery_t *s, float v, int on) {
  const uint32_t bg = RGB(30, 30, 34);
  fill(s->px, s->w, s->h, 0, 0, s->w, s->h, bg);
  if (!on) {
    text(s->px, s->w, s->h, 20, 11, "OFF", RGB(140, 140, 150));
  } else {
    char buf[8];
    fmt_volts(buf, v, 1);
    text(s->px, s->w, s->h, 2, 3, buf, RGB(235, 235, 240));
    float frac = (v - 6.0f) / (8.4f - 6.0f);
    if (frac < 0) frac = 0;
    if (frac > 1) frac = 1;
    uint32_t c = v >= 7.0f ? RGB(60, 200, 90) : v >= 6.4f ? RGB(240, 170, 40) : RGB(230, 60, 50);
    fill(s->px, s->w, s->h, 2, 20, s->w - 2, 29, RGB(60, 60, 68));
    fill(s->px, s->w, s->h, 3, 21, 3 + (int)((s->w - 6) * frac), 28, c);
  }
  buffer_write(s->fb, 0, (uint8_t *)s->px, s->w * s->h * 4);
}

static void update(battery_t *s, bool force) {
  float v = attr_read_float(s->a_volt);
  int on = attr_read_float(s->a_switch) >= 0.5f;
  if (!force && v == s->last_v && on == s->last_on) return;

  pin_dac_write(s->vbat, on ? v : 0.0f);
  render(s, v, on);
  if (on) printf("Battery: %.2f V\n", v);
  else printf("Battery: switched off\n");
  s->last_v = v;
  s->last_on = on;
}

static void on_timer(void *user_data) { update((battery_t *)user_data, false); }

void chip_init(void) {
  battery_t *s = calloc(1, sizeof(battery_t));
  s->vbat = pin_init("VBAT", ANALOG);
  pin_init("GND", INPUT);
  s->a_volt = attr_init_float("voltage", 7.4f);
  s->a_switch = attr_init_float("switch", 1.0f);

  s->fb = framebuffer_init(&s->w, &s->h);
  s->px = malloc(s->w * s->h * 4);
  update(s, true);

  const timer_config_t cfg = { .callback = on_timer, .user_data = s };
  timer_t t = timer_init(&cfg);
  timer_start(t, 10000, true);  // check the controls every 10 ms
}

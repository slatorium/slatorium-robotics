// Hobby servo (MG90D)
// Wokwi custom chip
//
// Pins
//   PWM    the control signal: 50 pulses a second; the pulse width sets the angle
//   V+     power, 5 V from the UBEC
//   GND    ground (the UBEC's GND)
//
// Behaviour
//   Pulse width -> angle: minUs = 0 degrees, maxUs = 180 degrees
//   (MG90D defaults: 600-2400 us).
//   The horn turns toward that angle at the servo's real speed, about
//   0.1 s per 60 degrees on 5 V.
//   V+ 4.5 V and up   full speed
//   V+ 3.0 to 4.5 V   "LOW V": it still moves, at half speed
//   V+ below 3 V      "NO PWR": it can't move
//   No pulse for 100 ms  "NO SIG": it holds where it is
//
// Display: a dial with the horn's position, and the angle in degrees.
// Target changes are printed in the Chips Console.
//
// Attributes (diagram.json "attrs", optional)
//   minUs, maxUs   pulse widths for 0 and 180 degrees (default 600, 2400)
//   speed          degrees per second at full power (default 600)

#include "wokwi-api.h"
#include <math.h>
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

enum { ST_OK, ST_LOWV, ST_NOPWR, ST_NOSIG };

typedef struct {
  pin_t pwm, vplus;
  float min_us, max_us, speed;
  float angle, target;
  uint64_t rise_ns, last_pulse_ns;
  bool have_pulse;
  int last_state;
  float last_drawn, last_printed_target;
  buffer_t fb;
  uint32_t w, h;
  uint32_t *px;
} servo_t;

static void line(servo_t *s, float x0, float y0, float x1, float y1, int thick, uint32_t c) {
  float dx = x1 - x0, dy = y1 - y0;
  int n = (int)(fabsf(dx) > fabsf(dy) ? fabsf(dx) : fabsf(dy)) + 1;
  for (int i = 0; i <= n; i++) {
    int x = (int)(x0 + dx * i / n + 0.5f), y = (int)(y0 + dy * i / n + 0.5f);
    fill(s->px, s->w, s->h, x - thick / 2, y - thick / 2, x - thick / 2 + thick, y - thick / 2 + thick, c);
  }
}

static void render(servo_t *s, int st) {
  const uint32_t bg = RGB(30, 30, 34), dim = RGB(90, 90, 100), ink = RGB(235, 235, 240);
  const float cx = s->w / 2.0f, cy = 40, r = 30;
  fill(s->px, s->w, s->h, 0, 0, s->w, s->h, bg);
  // dial: tick marks every 30 degrees from 0 (left) to 180 (right)
  for (int d = 0; d <= 180; d += 30) {
    float a = (180 - d) * 3.14159265f / 180;
    line(s, cx + cosf(a) * (r - 4), cy - sinf(a) * (r - 4), cx + cosf(a) * r, cy - sinf(a) * r, 1, dim);
  }
  // horn
  float a = (180 - s->angle) * 3.14159265f / 180;
  uint32_t horn = st == ST_NOPWR ? dim : st == ST_LOWV ? RGB(240, 170, 40) : RGB(255, 255, 255);
  line(s, cx, cy, cx + cosf(a) * (r - 6), cy - sinf(a) * (r - 6), 3, horn);
  fill(s->px, s->w, s->h, (int)cx - 3, (int)cy - 3, (int)cx + 4, (int)cy + 4, RGB(160, 160, 170));
  // readout
  if (st == ST_NOPWR) {
    text(s->px, s->w, s->h, (int)cx - 24, 48, "NO PWR", RGB(230, 60, 50));
  } else if (st == ST_NOSIG) {
    text(s->px, s->w, s->h, (int)cx - 24, 48, "NO SIG", RGB(240, 170, 40));
  } else {
    char buf[4];
    int deg = (int)(s->angle + 0.5f), n = 0;
    if (deg >= 100) buf[n++] = '0' + deg / 100;
    if (deg >= 10) buf[n++] = '0' + (deg / 10) % 10;
    buf[n++] = '0' + deg % 10;
    buf[n] = 0;
    int tx = (int)cx - (n * 8 + 6) / 2;
    text(s->px, s->w, s->h, tx, 48, buf, st == ST_LOWV ? RGB(240, 170, 40) : ink);
    int ox = tx + n * 8;  // degree sign: a small ring
    fill(s->px, s->w, s->h, ox, 48, ox + 4, 49, ink);
    fill(s->px, s->w, s->h, ox, 51, ox + 4, 52, ink);
    fill(s->px, s->w, s->h, ox, 48, ox + 1, 52, ink);
    fill(s->px, s->w, s->h, ox + 3, 48, ox + 4, 52, ink);
  }
  buffer_write(s->fb, 0, (uint8_t *)s->px, s->w * s->h * 4);
}

static void on_pwm(void *user_data, pin_t pin, uint32_t value) {
  servo_t *s = (servo_t *)user_data;
  uint64_t now = get_sim_nanos();
  if (value) {
    s->rise_ns = now;
    return;
  }
  float us = (now - s->rise_ns) / 1000.0f;
  if (us < 300 || us > 3000) return;  // not a servo pulse
  float deg = (us - s->min_us) / (s->max_us - s->min_us) * 180.0f;
  if (deg < 0) deg = 0;
  if (deg > 180) deg = 180;
  s->target = deg;
  s->last_pulse_ns = now;
  s->have_pulse = true;
}

static void on_timer(void *user_data) {
  servo_t *s = (servo_t *)user_data;
  uint64_t now = get_sim_nanos();
  float v = pin_adc_read(s->vplus);
  int st = v < 3.0f ? ST_NOPWR
         : (!s->have_pulse || now - s->last_pulse_ns > 100000000ULL) ? ST_NOSIG
         : v < 4.5f ? ST_LOWV : ST_OK;

  if (st == ST_OK || st == ST_LOWV) {
    float step = s->speed * (st == ST_LOWV ? 0.5f : 1.0f) * 0.01f;  // degrees per 10 ms
    float diff = s->target - s->angle;
    s->angle += diff > step ? step : diff < -step ? -step : diff;
    if (fabsf(s->target - s->last_printed_target) >= 1.0f) {
      printf("Servo: moving to %.0f degrees\n", s->target);
      s->last_printed_target = s->target;
    }
  }
  if (st != s->last_state) {
    if (st == ST_NOPWR) printf("Servo: no power on V+ (%.2f V)\n", v);
    else if (st == ST_NOSIG) printf("Servo: no control signal on PWM\n");
    else if (st == ST_LOWV) printf("Servo: low voltage on V+ (%.2f V), moving slowly\n", v);
    else printf("Servo: powered (%.2f V) and receiving pulses\n", v);
  }
  if (st != s->last_state || fabsf(s->angle - s->last_drawn) >= 0.5f) {
    render(s, st);
    s->last_drawn = s->angle;
  }
  s->last_state = st;
}

static float fattr(const char *name, float def) { return attr_read_float(attr_init_float(name, def)); }

void chip_init(void) {
  servo_t *s = calloc(1, sizeof(servo_t));
  s->pwm = pin_init("PWM", INPUT);
  s->vplus = pin_init("V+", ANALOG);
  pin_init("GND", INPUT);
  s->min_us = fattr("minUs", 600);
  s->max_us = fattr("maxUs", 2400);
  s->speed = fattr("speed", 600);
  s->angle = s->target = s->last_printed_target = 90;
  s->last_state = -1;
  s->last_drawn = -1000;

  s->fb = framebuffer_init(&s->w, &s->h);
  s->px = malloc(s->w * s->h * 4);

  const pin_watch_config_t watch = { .user_data = s, .edge = BOTH, .pin_change = on_pwm };
  pin_watch(s->pwm, &watch);
  const timer_config_t cfg = { .callback = on_timer, .user_data = s };
  timer_t t = timer_init(&cfg);
  timer_start(t, 10000, true);  // move and redraw every 10 ms
  on_timer(s);
}

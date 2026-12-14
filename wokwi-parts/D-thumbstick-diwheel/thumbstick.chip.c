// Thumbstick module (KY-023 / Wokwi-style) with PARTIAL movement
// Wokwi custom chip
//
// Pins
//   VCC, GND   wiring only
//   VRX, VRY   analog outputs, proportional to the X / Y sliders
//   SW         open-drain button: LOW while pressed, floating otherwise
//              (use pinMode(pin, INPUT_PULLUP))
//
// Controls (click the chip while simulating)
//   x, y       -100..100 %  – any position, not just full deflection
//   press      0/1
//
// Attributes (diagram.json "attrs", optional)
//   vref       full-scale output voltage, default 5.0. Wokwi's virtual ADCs
//              use a 5 V reference on every MCU, so 5.0 gives the full
//              0..4095 range on an ESP32 (like a real 3.3 V stick on 3.3 V).
//   invertX, invertY   set to 1 to flip an axis
//   noise      jitter in % of full scale, default 0 (try 1 for realism)
//   centerX, centerY   centre offset in % (real sticks rarely rest at exactly
//              mid-scale), default 0
//
// The display shows the stick position; the knob turns orange when pressed.

#include "wokwi-api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct {
  pin_t vrx, vry, sw;
  uint32_t ax, ay, apress;
  float vref, noise, cx, cy;
  bool inv_x, inv_y;
  float last_x, last_y;
  int last_press;
  uint32_t rng;
  buffer_t fb;
  uint32_t w, h;
  uint32_t *px;
} stick_t;

#define RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static float rnd(stick_t *s) {  // -1..1
  s->rng = s->rng * 1664525u + 1013904223u;
  return ((float)(s->rng >> 8) / 8388608.0f) - 1.0f;
}

static void put(stick_t *s, int x, int y, uint32_t c) {
  if (x >= 0 && y >= 0 && x < (int)s->w && y < (int)s->h) s->px[y * s->w + x] = c;
}

static void disc(stick_t *s, int cx, int cy, int r, uint32_t c) {
  for (int y = -r; y <= r; y++)
    for (int x = -r; x <= r; x++)
      if (x * x + y * y <= r * r) put(s, cx + x, cy + y, c);
}

static void render(stick_t *s, float x, float y, int pressed) {
  const uint32_t bg = RGB(30, 30, 34), well = RGB(55, 55, 62), grid = RGB(85, 85, 95);
  for (uint32_t i = 0; i < s->w * s->h; i++) s->px[i] = bg;
  int c = (int)s->w / 2, R = c - 4;
  disc(s, c, c, R, well);
  for (int i = -R; i <= R; i++) { put(s, c + i, c, grid); put(s, c, c + i, grid); }
  int kx = c + (int)(x / 100.0f * (R - 7));
  int ky = c - (int)(y / 100.0f * (R - 7));
  disc(s, kx, ky, 7, pressed ? RGB(255, 120, 40) : RGB(210, 210, 215));
  disc(s, kx, ky, 3, pressed ? RGB(200, 80, 20) : RGB(150, 150, 158));
  buffer_write(s->fb, 0, (uint8_t *)s->px, s->w * s->h * 4);
}

static void update(stick_t *s, bool force) {
  float x = attr_read_float(s->ax);
  float y = attr_read_float(s->ay);
  int pressed = attr_read_float(s->apress) >= 0.5f;

  // analog outputs (re-written every tick when noise is on)
  if (force || x != s->last_x || y != s->last_y || s->noise > 0) {
    float fx = (s->inv_x ? -x : x) + s->cx + s->noise * rnd(s);
    float fy = (s->inv_y ? -y : y) + s->cy + s->noise * rnd(s);
    pin_dac_write(s->vrx, clampf((fx + 100.0f) / 200.0f, 0, 1) * s->vref);
    pin_dac_write(s->vry, clampf((fy + 100.0f) / 200.0f, 0, 1) * s->vref);
  }

  if (force || pressed != s->last_press) {
    if (pressed) { pin_mode(s->sw, OUTPUT); pin_write(s->sw, LOW); }
    else pin_mode(s->sw, INPUT);  // open drain released
  }

  if (force || x != s->last_x || y != s->last_y || pressed != s->last_press) render(s, x, y, pressed);
  s->last_x = x; s->last_y = y; s->last_press = pressed;
}

static void on_timer(void *user_data) { update((stick_t *)user_data, false); }

static float fattr(const char *name, float def) { return attr_read_float(attr_init_float(name, def)); }

void chip_init(void) {
  stick_t *s = calloc(1, sizeof(stick_t));
  pin_init("VCC", INPUT);
  pin_init("GND", INPUT);
  s->vrx = pin_init("VRX", ANALOG);
  s->vry = pin_init("VRY", ANALOG);
  s->sw  = pin_init("SW", INPUT);

  s->ax = attr_init_float("x", 0);
  s->ay = attr_init_float("y", 0);
  s->apress = attr_init_float("press", 0);
  s->vref  = fattr("vref", 5.0f);
  s->noise = fattr("noise", 0);
  s->cx    = fattr("centerX", 0);
  s->cy    = fattr("centerY", 0);
  s->inv_x = fattr("invertX", 0) >= 0.5f;
  s->inv_y = fattr("invertY", 0) >= 0.5f;
  s->rng = 12345;

  s->fb = framebuffer_init(&s->w, &s->h);
  s->px = malloc(s->w * s->h * 4);

  update(s, true);

  const timer_config_t cfg = { .callback = on_timer, .user_data = s };
  timer_t t = timer_init(&cfg);
  timer_start(t, 10000, true);  // poll controls every 10 ms
}

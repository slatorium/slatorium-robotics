// DC motor – Wokwi custom chip (behavioural model, Tinkercad-style)
//
// Pins
//   M1, M2      motor terminals (digital). Both have weak pull-ups so a
//               high-impedance (coasting) driver reads as H,H.
//                 M1 M2 | effect
//                  H  L | drive forward  (+RPM, clockwise on screen)
//                  L  H | drive reverse  (-RPM)
//                  L  L | brake (terminals shorted)
//                  H  H | coast (also: driver off / disconnected)
//               PWM on either pin is averaged, so speed follows duty cycle.
//   ENCA, ENCB  quadrature encoder outputs (optional), "ppr" pulses/rev.
//
// Attributes (set in diagram.json "attrs", all optional)
//   rpm       no-load speed at 100% drive          default 200 (TT gear motor)
//   ppr       encoder pulses per revolution          default 20
//   tauMs     spin-up / brake time constant (ms)     default 150
//   coastMs   coast-down time constant (ms)          default 400
// Control (slider while simulating)
//   load      0–100 % mechanical load; 100 % = stall
//
// The display shows the rotor turning and the current RPM.

#include "wokwi-api.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

#define TICK_US     100       // physics + encoder update rate
#define FRAME_NS    33000000  // ~30 fps display refresh
#define FILTER_S    0.005     // PWM averaging window (5 ms)

typedef struct {
  pin_t m1, m2, enca, encb;
  uint32_t load_attr;
  double max_rpm, ppr, tau, tau_coast;

  int drive;        // -1, 0, +1 for the current pin state
  int active;       // 1 when driven or braked, 0 when coasting
  double v_f;       // filtered drive (averaged PWM), -1..1
  double a_f;       // filtered "actively driven" fraction, 0..1
  double rpm;
  double revs;      // rotor position in revolutions
  int64_t last_q;   // last encoder quarter-step
  uint64_t last_ns;
  uint64_t frame_ns;

  buffer_t fb;
  uint32_t w, h;
  uint32_t *px;
} motor_t;

// ---------- small math helpers (no libm needed) ----------
#define PI 3.14159265358979

static double fsin(double x) {
  // reduce to [-PI, PI]
  x -= (double)(int64_t)(x / (2 * PI)) * 2 * PI;
  if (x > PI) x -= 2 * PI;
  if (x < -PI) x += 2 * PI;
  // fold to [-PI/2, PI/2]
  if (x > PI / 2) x = PI - x;
  if (x < -PI / 2) x = -PI - x;
  double x2 = x * x;
  return x * (1 - x2 / 6 * (1 - x2 / 20 * (1 - x2 / 42)));
}
static double fcos(double x) { return fsin(x + PI / 2); }

static int64_t ffloor(double x) {
  int64_t i = (int64_t)x;
  return (x < 0 && (double)i != x) ? i - 1 : i;
}

// ---------- physics ----------
static void read_state(motor_t *m) {
  bool a = pin_read(m->m1) == HIGH;
  bool b = pin_read(m->m2) == HIGH;
  if (a && !b)       { m->drive = 1;  m->active = 1; }  // forward
  else if (!a && b)  { m->drive = -1; m->active = 1; }  // reverse
  else if (!a && !b) { m->drive = 0;  m->active = 1; }  // brake
  else               { m->drive = 0;  m->active = 0; }  // coast
}

static void integrate(motor_t *m, uint64_t now) {
  if (now <= m->last_ns) return;
  double dt = (double)(now - m->last_ns) * 1e-9;
  m->last_ns = now;

  double k = dt / (FILTER_S + dt);
  m->v_f += ((double)m->drive - m->v_f) * k;
  m->a_f += ((double)m->active - m->a_f) * k;

  double load = (double)attr_read(m->load_attr) / 100.0;
  if (load > 1) load = 1;
  double target = m->max_rpm * (1.0 - load) * m->v_f;
  double rate = m->a_f / m->tau + (1.0 - m->a_f) / m->tau_coast;
  if (load > 0) rate += load * 4.0 / m->tau;  // load also drags it down
  double step = rate * dt;
  if (step > 1) step = 1;
  m->rpm += (target - m->rpm) * step;
  if (m->rpm > -0.05 && m->rpm < 0.05 && target == 0) m->rpm = 0;

  m->revs += m->rpm / 60.0 * dt;
}

static void update_encoder(motor_t *m) {
  int64_t q = ffloor(m->revs * m->ppr * 4.0);
  if (q == m->last_q) return;
  m->last_q = q;
  int s = (int)(((q % 4) + 4) % 4);  // Gray sequence 00,10,11,01
  pin_write(m->enca, (s == 1 || s == 2) ? HIGH : LOW);
  pin_write(m->encb, (s >= 2) ? HIGH : LOW);
}

// ---------- drawing ----------
#define RGB(r, g, b) (0xFF000000u | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r))

static void put(motor_t *m, int x, int y, uint32_t c) {
  if (x >= 0 && y >= 0 && x < (int)m->w && y < (int)m->h) m->px[y * m->w + x] = c;
}

static void disc(motor_t *m, int cx, int cy, int r, uint32_t c) {
  for (int y = -r; y <= r; y++)
    for (int x = -r; x <= r; x++)
      if (x * x + y * y <= r * r) put(m, cx + x, cy + y, c);
}

static void ring(motor_t *m, int cx, int cy, int r0, int r1, uint32_t c) {
  for (int y = -r1; y <= r1; y++)
    for (int x = -r1; x <= r1; x++) {
      int d = x * x + y * y;
      if (d <= r1 * r1 && d >= r0 * r0) put(m, cx + x, cy + y, c);
    }
}

static void spoke(motor_t *m, int cx, int cy, double ang, int r0, int r1, uint32_t c) {
  double cs = fcos(ang), sn = fsin(ang);
  for (double r = r0; r <= r1; r += 0.5) {
    int x = cx + (int)(cs * r + 0.5), y = cy + (int)(sn * r + 0.5);
    put(m, x, y, c); put(m, x + 1, y, c); put(m, x, y + 1, c); put(m, x + 1, y + 1, c);
  }
}

// 3x5 font: digits, '-', ' ', 'R', 'P', 'M'
static const uint8_t FONT[][5] = {
  {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
  {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
  {0,0,7,0,0},{0,0,0,0,0},{6,5,6,5,5},{6,5,6,4,4},{5,7,7,5,5},
};
static int glyph(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  switch (ch) { case '-': return 10; case 'R': return 12; case 'P': return 13; case 'M': return 14; }
  return 11;
}

static void text(motor_t *m, const char *s, int y, uint32_t c) {
  int n = 0; while (s[n]) n++;
  int x0 = ((int)m->w - n * 8 + 2) / 2;
  for (int i = 0; i < n; i++) {
    const uint8_t *g = FONT[glyph(s[i])];
    for (int row = 0; row < 5; row++)
      for (int col = 0; col < 3; col++)
        if (g[row] & (4 >> col)) {
          int x = x0 + i * 8 + col * 2, yy = y + row * 2;
          put(m, x, yy, c); put(m, x + 1, yy, c); put(m, x, yy + 1, c); put(m, x + 1, yy + 1, c);
        }
  }
}

static void render(motor_t *m) {
  const uint32_t bg = RGB(30, 30, 34), can = RGB(150, 150, 158), rim = RGB(90, 90, 98);
  const uint32_t face = RGB(60, 60, 68), hub = RGB(200, 200, 205);
  for (uint32_t i = 0; i < m->w * m->h; i++) m->px[i] = bg;

  int cx = (int)m->w / 2, cy = 38;
  disc(m, cx, cy, 36, can);
  ring(m, cx, cy, 34, 36, rim);
  disc(m, cx, cy, 28, face);

  double ang = (m->revs - (double)ffloor(m->revs)) * 2 * PI - PI / 2;
  spoke(m, cx, cy, ang, 4, 26, RGB(255, 120, 40));            // marker spoke
  spoke(m, cx, cy, ang + 2 * PI / 3, 4, 22, RGB(170, 170, 180));
  spoke(m, cx, cy, ang + 4 * PI / 3, 4, 22, RGB(170, 170, 180));
  disc(m, cx, cy, 5, hub);

  char buf[16];
  int r = (int)(m->rpm < 0 ? m->rpm - 0.5 : m->rpm + 0.5);
  int neg = r < 0; if (neg) r = -r;
  char digits[8]; int nd = 0;
  do { digits[nd++] = (char)('0' + r % 10); r /= 10; } while (r && nd < 6);
  int p = 0;
  if (neg) buf[p++] = '-';
  while (nd) buf[p++] = digits[--nd];
  const char *unit = " RPM";
  while (*unit) buf[p++] = *unit++;
  buf[p] = 0;
  uint32_t col = (m->rpm > 0.5 || m->rpm < -0.5) ? RGB(90, 230, 120) : RGB(150, 150, 150);
  text(m, buf, 78, col);

  buffer_write(m->fb, 0, (uint8_t *)m->px, m->w * m->h * 4);
}

// ---------- callbacks ----------
static void on_pin_change(void *user_data, pin_t pin, uint32_t value) {
  (void)pin; (void)value;
  motor_t *m = (motor_t *)user_data;
  integrate(m, get_sim_nanos());  // finish the interval with the old state
  read_state(m);
}

static void on_tick(void *user_data) {
  motor_t *m = (motor_t *)user_data;
  uint64_t now = get_sim_nanos();
  integrate(m, now);
  update_encoder(m);
  if (now - m->frame_ns >= FRAME_NS) {
    m->frame_ns = now;
    render(m);
  }
}

static double attr_or(const char *name, uint32_t def) {
  uint32_t v = attr_read(attr_init(name, def));
  return (double)(v ? v : def);
}

void chip_init(void) {
  motor_t *m = calloc(1, sizeof(motor_t));

  m->m1 = pin_init("M1", INPUT_PULLUP);
  m->m2 = pin_init("M2", INPUT_PULLUP);
  m->enca = pin_init("ENCA", OUTPUT_LOW);
  m->encb = pin_init("ENCB", OUTPUT_LOW);

  m->max_rpm   = attr_or("rpm", 200);
  m->ppr       = attr_or("ppr", 20);
  m->tau       = attr_or("tauMs", 150) / 1000.0;
  m->tau_coast = attr_or("coastMs", 400) / 1000.0;
  m->load_attr = attr_init("load", 0);

  m->fb = framebuffer_init(&m->w, &m->h);
  m->px = malloc(m->w * m->h * 4);

  m->last_ns = get_sim_nanos();
  read_state(m);

  const pin_watch_config_t watch = {
    .user_data = m, .edge = BOTH, .pin_change = on_pin_change,
  };
  pin_watch(m->m1, &watch);
  pin_watch(m->m2, &watch);

  const timer_config_t tcfg = { .callback = on_tick, .user_data = m };
  timer_t t = timer_init(&tcfg);
  timer_start(t, TICK_US, true);

  render(m);
}

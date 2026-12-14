// Adafruit #3297 – DRV8833 dual H-bridge motor driver
// Wokwi custom chip (behavioural model)
//
// Per bridge (x = A or B), from the DRV8833 datasheet:
//   xIN1 xIN2 | xOUT1 xOUT2 | mode
//    0    0   |   Z     Z   | coast / fast decay
//    1    0   |   H     L   | forward
//    0    1   |   L     H   | reverse
//    1    1   |   L     L   | brake / slow decay
//
// SLP: internal pulldown – chip is off (all outputs Z) unless driven HIGH.
// FLT: open-drain, pulled LOW while a fault is active. Use a pullup
//      (e.g. pinMode(FLT, INPUT_PULLUP)). Toggle a fault from the chip's
//      control panel during simulation to test your fault handling.
// VM: motor supply (2.7-10.8 V). Below 2.7 V the outputs switch off, as the
//     real chip's under-voltage lockout does. Wire it to the battery.
// GND, ASEN, BSEN: present for wiring only; not modelled.
//
// Outputs follow the inputs on every edge, so PWM passes straight through.

#include "wokwi-api.h"
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#define VM_MIN 2.7f   // under-voltage lockout threshold

typedef struct {
  pin_t in1, in2, out1, out2;
} bridge_t;

typedef struct {
  bridge_t a, b;
  pin_t slp, flt, vm;
  uint32_t fault_attr;
  bool fault;
  bool vm_ok;
} chip_state_t;

static void set_out(pin_t pin, int level) {
  // level: 0 = LOW, 1 = HIGH, -1 = high impedance
  if (level < 0) {
    pin_mode(pin, INPUT);
  } else {
    pin_mode(pin, OUTPUT);
    pin_write(pin, level ? HIGH : LOW);
  }
}

static void update_bridge(chip_state_t *chip, bridge_t *br) {
  bool enabled = pin_read(chip->slp) == HIGH && !chip->fault && chip->vm_ok;
  bool in1 = pin_read(br->in1) == HIGH;
  bool in2 = pin_read(br->in2) == HIGH;

  if (!enabled || (!in1 && !in2)) {  // off or coast
    set_out(br->out1, -1);
    set_out(br->out2, -1);
  } else if (in1 && in2) {           // brake
    set_out(br->out1, 0);
    set_out(br->out2, 0);
  } else {                           // forward / reverse
    set_out(br->out1, in1);
    set_out(br->out2, in2);
  }
}

static void update_all(chip_state_t *chip) {
  update_bridge(chip, &chip->a);
  update_bridge(chip, &chip->b);
  set_out(chip->flt, chip->fault ? 0 : -1);  // open drain
}

static void on_pin_change(void *user_data, pin_t pin, uint32_t value) {
  (void)pin;
  (void)value;
  update_all((chip_state_t *)user_data);
}

static void on_timer(void *user_data) {
  chip_state_t *chip = (chip_state_t *)user_data;
  bool fault = attr_read(chip->fault_attr) != 0;
  float vm = pin_adc_read(chip->vm);
  bool vm_ok = vm >= VM_MIN;
  if (vm_ok != chip->vm_ok) {
    if (vm_ok) {
      printf("DRV8833: VM %.2f V, motor outputs enabled\n", vm);
    } else {
      printf("DRV8833: VM %.2f V, below %.1f V: outputs off (under-voltage lockout)\n", vm, VM_MIN);
    }
  }
  if (fault != chip->fault || vm_ok != chip->vm_ok) {
    chip->fault = fault;
    chip->vm_ok = vm_ok;
    update_all(chip);
  }
}

void chip_init(void) {
  chip_state_t *chip = malloc(sizeof(chip_state_t));

  chip->a.in1  = pin_init("AIN1", INPUT);
  chip->a.in2  = pin_init("AIN2", INPUT);
  chip->a.out1 = pin_init("AOUT1", INPUT);
  chip->a.out2 = pin_init("AOUT2", INPUT);
  chip->b.in1  = pin_init("BIN1", INPUT);
  chip->b.in2  = pin_init("BIN2", INPUT);
  chip->b.out1 = pin_init("BOUT1", INPUT);
  chip->b.out2 = pin_init("BOUT2", INPUT);
  chip->slp    = pin_init("SLP", INPUT_PULLDOWN);
  chip->flt    = pin_init("FLT", INPUT);
  chip->vm     = pin_init("VM", ANALOG);
  pin_init("GND", INPUT);
  pin_init("ASEN", INPUT);
  pin_init("BSEN", INPUT);

  chip->fault_attr = attr_init("fault", 0);
  chip->fault = false;
  chip->vm_ok = false;   // checked by the timer within 10 ms

  const pin_watch_config_t watch = {
    .user_data = chip,
    .edge = BOTH,
    .pin_change = on_pin_change,
  };
  pin_t inputs[] = { chip->a.in1, chip->a.in2, chip->b.in1, chip->b.in2, chip->slp };
  for (int i = 0; i < 5; i++) {
    pin_watch(inputs[i], &watch);
  }

  // Poll the "fault" control and the VM voltage every 10 ms
  const timer_config_t timer_cfg = {
    .callback = on_timer,
    .user_data = chip,
  };
  timer_t timer = timer_init(&timer_cfg);
  timer_start(timer, 10000, true);

  update_all(chip);
}

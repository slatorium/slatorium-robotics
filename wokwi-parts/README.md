# Custom Wokwi Parts

Wokwi custom chips for simulating small battery-powered ESP32-S3 robots:
the battery, regulators, motor driver, motors, servo and a thumbstick with
proportional movement. Wokwi's built-in parts don't cover these: it has no
DC motor or H-bridge, its joystick only reports full deflection, and its
resistors don't make analog voltage dividers.

The parts come in three project folders, one per topic. Each folder is a
complete Wokwi project's parts plus its `diagram.json`, so it holds every
part that project uses, even where another folder has the same one.

| Project | Folder | Parts |
|---|---|---|
| **B: battery power** | [`B-battery-power/`](#b-battery-power) | Battery, MPM3610, voltage divider (+ Wokwi's own joystick) |
| **C: button and servo** | [`C-button-servo/`](#c-button-and-servo) | Battery, MPM3610, UBEC, 1000 µF capacitor, servo (+ Wokwi's push button) |
| **D: thumbstick diwheel** | [`D-thumbstick-diwheel/`](#d-thumbstick-diwheel) | Battery, MPM3610, DRV8833, two DC motors, thumbstick |

Each part is two files, `<name>.chip.c` and `<name>.chip.json`. Most of
them draw a small live display on the part (voltage, angle, RPM or stick
position), and many have sliders you can move while the simulation runs.

## The parts

| Part | File (first project it's in) | Pins | What it does |
|---|---|---|---|
| 2S Li-ion battery | [`battery-2s`](B-battery-power/battery-2s.chip.c) | VBAT, GND | 7.4 V pack. Sliders for pack voltage (3.0–8.4 V) and an on/off switch. Charge bar: green above 7.0 V, amber to 6.4 V, red below |
| MPM3610 3.3 V buck (Adafruit #4683) | [`mpm3610`](B-battery-power/mpm3610.chip.c) | VIN, GND, VOUT | Holds 3.3 V from 4.5 V in; shuts off below 3.9 V (under-voltage lockout); warns above 21 V |
| 5 V UBEC (Adafruit #1385) | [`ubec-5v`](C-button-servo/ubec-5v.chip.c) | VIN, GND, VOUT | Holds 5.0 V from about 6.1 V in; sags below that (dropout); off below 3 V |
| Voltage divider | [`voltage-divider`](B-battery-power/voltage-divider.chip.c) | IN, GND, OUT | Two resistors, default 100 k / 33 k, for reading a battery on an ADC pin |
| 1000 µF capacitor | [`capacitor-1000uf`](C-button-servo/capacitor-1000uf.chip.c) | POS, NEG | Can't show current, but shows `REV` if wired backwards and `OVER` above its voltage rating |
| Hobby servo (MG90D) | [`servo`](C-button-servo/servo.chip.c) | PWM, V+, GND | Turns at a real servo's speed; slows on low voltage, stops with no power, holds with no signal. Animates on the ESP32-S3, unlike Wokwi's built-in servo |
| DRV8833 (Adafruit #3297) | [`drv8833`](D-thumbstick-diwheel/drv8833.chip.c) | SLP, AIN1/2, BIN1/2, FLT, VM, GND, outputs | Dual H-bridge with the datasheet truth table, SLP sleep, open-drain FLT (fault slider) and VM under-voltage lockout |
| DC motor | [`dc-motor`](D-thumbstick-diwheel/dc-motor.chip.c) | M1, M2, ENCA, ENCB | Spin-up and coast-down, PWM averaging, quadrature encoder outputs, load slider (100 % = stall) |
| Thumbstick | [`thumbstick`](D-thumbstick-diwheel/thumbstick.chip.c) | VCC, GND, SW, VRY, VRX | X/Y sliders for **any** position from −100 to 100 %, plus press. Optional noise and off-centre rest position |

Settings marked as attributes go in the part's `attrs` in `diagram.json`.
For example, a slower motor with a finer encoder:

```json
{ "type": "chip-dc-motor", "id": "motorL", "attrs": { "rpm": "120", "ppr": "40" } }
```

The comment block at the top of each `.chip.c` file lists every pin,
control and attribute.

| Part | Attributes (defaults) |
|---|---|
| `battery-2s` | `voltage` (7.4), `switch` (1) |
| `mpm3610` | `vout` (3.3), `vinMin` (4.5), `uvlo` (3.9) |
| `ubec-5v` | `vout` (5.0), `dropout` (1.1) |
| `voltage-divider` | `rTop` (100000), `rBottom` (33000) |
| `capacitor-1000uf` | `rating` (10) |
| `servo` | `minUs` (600), `maxUs` (2400), `speed` (600 °/s) |
| `dc-motor` | `rpm` (200), `ppr` (20), `tauMs` (150), `coastMs` (400) |
| `thumbstick` | `vref` (5.0), `invertX`, `invertY` (0), `noise` (0), `centerX`, `centerY` (0) |

## Adding a part to a Wokwi project

1. Open your project on [wokwi.com](https://wokwi.com).
2. Open the file tabs' drop-down menu (the arrow next to the tabs) and choose
   **New file...** (or **Upload file(s)...** to add the downloaded files).
   Name it exactly as in this folder, e.g. `servo.chip.json`, and paste in
   that file's contents. Do the same for `servo.chip.c`.
3. In `diagram.json`, add the part with the type `chip-` plus its name,
   e.g. `{ "type": "chip-servo", "id": "servo1", "top": 0, "left": 300, "attrs": {} }`.
4. Wire it in the diagram editor like any other part, then start the
   simulation. Wokwi compiles the chip when the simulation starts. Click a
   part to open its sliders. The **Chips Console** shows each part's messages.

## The projects

Each folder's `diagram.json` is the wiring for that project. To rebuild it on
[wokwi.com](https://wokwi.com): start a new ESP32-S3 project, replace its
`diagram.json` with the folder's, add every `.chip.c` and `.chip.json` from
the folder as above, and add your sketch.

### B: battery power

Files: [`diagram.json`](B-battery-power/diagram.json),
`battery-2s`, `mpm3610`, `voltage-divider` (`.chip.c` + `.chip.json` each).

A 2S battery feeds the MPM3610, which powers the ESP32-S3 through its 3V3
pin. The voltage divider brings the battery voltage down to GPIO1 so the
sketch can read it. Wokwi's analog joystick is on GPIO3 / GPIO8, with its
button on GPIO18.

### C: button and servo

Files: [`diagram.json`](C-button-servo/diagram.json),
`battery-2s`, `mpm3610`, `ubec-5v`, `capacitor-1000uf`, `servo`.

The battery feeds the MPM3610 (logic) and the UBEC (servo power), with the
1000 µF capacitor across the servo's 5 V. A push button on GPIO16 toggles the
servo, whose signal is on GPIO41.

### D: thumbstick diwheel

Files: [`diagram.json`](D-thumbstick-diwheel/diagram.json),
`battery-2s`, `mpm3610`, `drv8833`, `dc-motor`, `thumbstick`.

The thumbstick (GPIO3 / GPIO8, button on GPIO18) drives two DC motors
through the DRV8833: left motor on GPIO4 / GPIO5, right on GPIO6 / GPIO7,
SLP on GPIO9 and FLT on GPIO10. The battery feeds the DRV8833's VM directly
and the ESP32-S3 through the MPM3610. The diagram sets a little noise and an
off-centre rest position on the stick, like a real one.

## Limits

- Wokwi doesn't simulate current, so nothing here shows a voltage dip, a
  stalled motor's current draw or a battery running down under load.
- Wokwi doesn't simulate Bluetooth on the ESP32, so the robots' BLE link
  can't run in it.

// potentiometer_arm_6dof.ino
//
// Reads six rotary potentiometers on A0..A5 — one per arm joint — and
// streams all six angles as a single comma-separated line over serial each
// cycle, at 115200 baud:
//   "angle1,angle2,angle3,angle4,angle5,angle6\n"
// in the order A0->Revolute 1, A1->Revolute 2, ... A5->Revolute 6, matching
// BASE-(Revolute 1)-SHOULDER-(Revolute 2)-ARM-(Revolute 3)-FOREARM-
// (Revolute 4)-WRIST-(Revolute 5)-HAND-(Revolute 6)-THUMB.
// Read by isaac_sim_arm_pot_control.py.
//
// Assumes standard rotary potentiometers that stay wherever you leave them
// (NOT spring-return like a thumbstick): each one wired wiper->its analog
// pin, outer legs to 5V/GND, full physical sweep end-to-end mapped linearly
// to that joint's real min/max angle. If any of these turn out to be
// spring-centered instead, this will need the calibration/deadzone logic
// from potentiometer_to_arm_shoulder.ino instead.
//
// If a joint moves the wrong direction relative to its pot's turn direction,
// that's a wiring fix (swap that pot's two outer legs), not a code change.

const int NUM_JOINTS = 6;
const int POT_PINS[NUM_JOINTS] = { A0, A1, A2, A3, A4, A5 };

// Joint angle limits in degrees, in A0..A5 / Revolute 1..6 order — taken
// directly from the limits set on each joint in Fusion.
const float MIN_ANGLE_DEG[NUM_JOINTS] = { -120.0, -190.0,    0.0,  -95.0, -120.0,    0.0 };
const float MAX_ANGLE_DEG[NUM_JOINTS] = {  120.0,   10.0,  180.0,   95.0,  120.0,  100.0 };

float mapFloat(float x, float inMin, float inMax, float outMin, float outMax) {
  return (x - inMin) * (outMax - outMin) / (inMax - inMin) + outMin;
}

void setup() {
  Serial.begin(115200);
}

void loop() {
  for (int i = 0; i < NUM_JOINTS; i++) {
    int raw = analogRead(POT_PINS[i]);
    float angleDeg = mapFloat(raw, 0, 1023, MIN_ANGLE_DEG[i], MAX_ANGLE_DEG[i]);
    Serial.print(angleDeg, 2);
    if (i < NUM_JOINTS - 1) {
      Serial.print(",");
    }
  }
  Serial.println();
  delay(20);  // ~50 Hz, same cadence as the single-joint test
}

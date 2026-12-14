# isaac_sim_arm_pot_control.py
#
# Paste into Isaac Sim's Script Editor (Window > Script Editor) and press
# Run. Press Play in the viewport first so physics is active.
#
# Reads six comma-separated joint angles (degrees) per line from
# potentiometer_arm_6dof.ino and drives all six of the arm's revolute
# joints to follow them — each one smoothed independently, the same fix
# that eliminated the base-shake seen in the single-shoulder test (snapping
# a Target Position in one jump imparts a reaction impulse through the
# Fixed base; ramping it gradually instead avoids that).
#
# Fill in the placeholders below before running. ROBOT_PRIM_PATH and the
# exact joint names especially need re-checking against this new import —
# they are NOT guaranteed to match the single-component test.

import numpy as np
import omni.kit.app
import omni.timeline

# Install pyserial into this app's own Python at runtime — simpler than
# hunting for a standalone python.bat/python.sh on disk, and works the same
# way regardless of how Isaac Sim is installed on this machine. Safe to
# leave in permanently: installs are cached, so after the first run this is
# a fast no-op.
try:
    import omni.kit.pipapi
    omni.kit.pipapi.install("pyserial", module="serial")
except Exception as e:
    print(f"omni.kit.pipapi install of pyserial failed or unavailable ({e}); "
          f"if the next import fails, install pyserial into this app's own "
          f"Python manually instead (see the README).")

import serial

from isaacsim.core.prims import Articulation
# NOTE: confirmed via a live dir(robot) dump that this install's
# isaacsim.core.prims.impl.articulation.Articulation has no
# get_articulation_controller()/apply_action()-via-controller and no
# get_dof_positions()/set_dof_position_targets() either — both of those were
# guesses based on migration docs that turned out wrong for this class. The
# real, confirmed API is a batched VIEW (it can wrap multiple prims matching
# a pattern — note the `count`/`prims`/`prim_paths` properties on it — so
# even with a single robot, array results come back shaped (count, num_dof),
# i.e. (1, 6) here, not flat (6,)). Real method names: get_joint_positions()
# and set_joint_position_targets(positions, joint_indices=...), used below.
# If your install differs, run this once to get the real picture rather
# than guessing again:
#   print([m for m in dir(robot) if not m.startswith("_")])

# The prim carrying the Articulation Root API — check this against YOUR
# actual import (see the README's Articulation Root snippet for the
# reliable way to find it). It isn't necessarily a link/Xform — on this
# package's own confirmed Isaac Sim 6.2 test it turned out to be a
# Geometry/base_link prim nested under the top-level imported prim (a
# third distinct shape of answer vs. 5.1's root_joint and 2023.1.1's bare
# base_link). The value below matches that confirmed 6.2 test; it's still
# worth verifying against your own import rather than assuming it carries
# over unchanged.
ROBOT_PRIM_PATH = "/robot_isaac_ready/Geometry/base_link"

SERIAL_PORT = "COM14"    # confirmed on this package's own 6.2 test; e.g. "/dev/ttyACM0" on Linux — check Device Manager > Ports on Windows for YOUR machine
BAUD = 115200

# Joint names from the Stage tree, in the SAME order the Arduino sends them
# (A0..A5). The values below are this package's own confirmed Isaac Sim 6.2
# test — USD-mangled (tn__RevoluteN_n9) because at least one joint name
# still had a literal space in it rather than cleanly converting to an
# underscore (see the README's joint-naming note, and the mangled-names
# Troubleshooting entry). Don't assume these carry over to your own
# import — confirm via `print(robot.dof_names)` after
# `robot.initialize()` instead of guessing.
JOINT_NAMES = ["tn__Revolute1_n9", "tn__Revolute2_n9", "tn__Revolute3_n9",
               "tn__Revolute4_n9", "tn__Revolute5_n9", "tn__Revolute6_n9"]

# Safety clamp, degrees, same order as JOINT_NAMES — set these to YOUR
# joints' real limits as set in Fusion. Must match
# potentiometer_arm_6dof.ino's arrays exactly. The values below are this
# project's own confirmed limits (checked directly against Fusion's joint
# definitions, not just the exported URDF) for a 6-DOF arm
# (base-shoulder-arm-forearm-wrist-hand-thumb) — still worth verifying
# against your own model rather than assuming they carry over unchanged.
MIN_ANGLE_DEG = [-120.0, -190.0,    0.0,  -95.0, -120.0,    0.0]
MAX_ANGLE_DEG = [ 120.0,   10.0,  180.0,   95.0,  120.0,  100.0]

# How quickly each joint's commanded target catches up to its latest pot
# reading, per frame. 1.0 = snap instantly (what caused the earlier shake).
# Smaller = smoother/slower response; tune per-joint later if needed by
# turning this into a list instead of one shared value.
SMOOTHING = 0.1

NUM_JOINTS = len(JOINT_NAMES)
assert len(MIN_ANGLE_DEG) == NUM_JOINTS and len(MAX_ANGLE_DEG) == NUM_JOINTS

# The Timeline stops at its default end time unless looping is on — this bit
# us on the single-joint test (arm froze after a few seconds). Set it here
# automatically instead of as a separate manual step.
omni.timeline.get_timeline_interface().set_looping(True)

def _as_numpy(x):
    """Defensive: handles a Warp array (wp.array) if this install's methods
    ever return one, in addition to a plain numpy array/list."""
    return x.numpy() if hasattr(x, "numpy") else np.asarray(x)


robot = Articulation(ROBOT_PRIM_PATH)
robot.initialize()  # requires the timeline to be playing

joint_indices = np.array([robot.get_dof_index(name) for name in JOINT_NAMES])

# --- Sanity-check units once, by hand, before trusting this blindly ---
# Isaac Sim's joint positions generally work in RADIANS even though a
# joint's Limit attribute is commonly shown in DEGREES in the Property
# panel — print the current values once so you can eyeball that they're in
# a sane range rather than assume.
#
# get_joint_positions() returns shape (count, num_dof) — (1, 6) here, one
# row per wrapped prim (we only have one robot) — not a flat (6,) array.
# The [0] below drops that leading "how many robots" dimension.
all_positions = _as_numpy(robot.get_joint_positions())[0]
print("Current joint positions (should be in radians), in Revolute 1..6 order:",
      [float(all_positions[i]) for i in joint_indices])

# If this script already ran once in this same Isaac Sim session, the
# Script Editor's Python process didn't restart — the `ser` object that
# earlier run created may still be alive and still holding this port open,
# even though that run looked "stopped" from the viewport's perspective.
# That's the single most common cause of PermissionError('Access is
# denied') on a re-run. Close any such leftover connection defensively
# before opening a fresh one, so re-running this script never requires a
# separate manual `ser.close()` step first.
try:
    ser.close()
    print(f"Closed a leftover serial connection on {SERIAL_PORT} from a previous run.")
except NameError:
    pass  # no previous `ser` exists yet in this session — nothing to close
except Exception:
    pass  # already closed, or not closeable — fine either way

ser = serial.Serial(SERIAL_PORT, BAUD, timeout=0)
_buffer = ""

_current_target_rad = np.array([all_positions[i] for i in joint_indices], dtype=float)

# Tracks whether the LAST read attempt raised (a real failure — the
# connection dropped) as opposed to simply "no new complete line arrived
# yet" (normal — most frames won't have one ready, since the Arduino's
# ~50 Hz send rate and Isaac Sim's own frame rate aren't synchronized).
# Without this distinction, any read exception gets silently turned into
# the same "nothing new" result as a completely normal frame — which is
# why a dropped connection shows no error and just looks like the arm
# freezing after a while.
_serial_broken = False
_warned_broken = False
_reconnect_cooldown = 0
RECONNECT_RETRY_FRAMES = 120  # ~2 seconds at 60 FPS between reconnect attempts


def _read_latest_angles_deg():
    """Returns a list of NUM_JOINTS floats (degrees) from the newest complete
    line in the buffer, or None if no new complete line has arrived yet.
    Sets the module-level _serial_broken flag when the read itself raised,
    which _on_update uses to warn once and attempt reconnection."""
    global _buffer, _serial_broken
    try:
        data = ser.read(ser.in_waiting or 1).decode("ascii", errors="ignore")
        _serial_broken = False
    except Exception:
        _serial_broken = True
        return None
    if not data:
        return None
    _buffer += data
    latest = None
    while "\n" in _buffer:
        line, _buffer = _buffer.split("\n", 1)
        line = line.strip()
        if not line:
            continue
        parts = line.split(",")
        if len(parts) != NUM_JOINTS:
            continue  # partial/garbled line (e.g. mid-write) — skip it, don't crash
        try:
            latest = [float(p) for p in parts]
        except ValueError:
            pass
    return latest


# Rate-limited diagnostic: prints the latest decoded pot angles and the
# robot's actual current joint positions about once a second, instead of
# every frame, so you can directly see whether real serial data is
# arriving and being parsed, and whether set_joint_position_targets() is
# actually reaching the physics — rather than inferring either from
# silence. Comment out the whole DIAG block below once things are working.
DIAG = True
_diag_frame_counter = 0
DIAG_EVERY_N_FRAMES = 60  # about once a second at 60 FPS
_diag_last_angles_deg = None


def _on_update(event):
    global _current_target_rad, ser
    global _warned_broken, _reconnect_cooldown
    global _diag_frame_counter, _diag_last_angles_deg

    angles_deg = _read_latest_angles_deg()
    if angles_deg is not None:
        _diag_last_angles_deg = angles_deg

    if _serial_broken:
        if not _warned_broken:
            print(f"Lost the serial connection on {SERIAL_PORT} — the arm will hold its "
                  f"last commanded position and this script will keep retrying the "
                  f"connection in the background every ~2 seconds. A common cause on "
                  f"Windows: USB selective-suspend/power management on this port — "
                  f"Device Manager > Ports (COM & LPT) > this port > Properties > "
                  f"Power Management tab > uncheck 'Allow the computer to turn off "
                  f"this device to save power'.")
            _warned_broken = True
        if _reconnect_cooldown <= 0:
            try:
                ser.close()
            except Exception:
                pass
            try:
                ser = serial.Serial(SERIAL_PORT, BAUD, timeout=0)
                print("Serial connection re-established.")
                _warned_broken = False
            except Exception:
                pass  # still down — will retry again after the next cooldown
            _reconnect_cooldown = RECONNECT_RETRY_FRAMES
        else:
            _reconnect_cooldown -= 1

    if angles_deg is not None:
        for i in range(NUM_JOINTS):
            clamped_deg = max(MIN_ANGLE_DEG[i], min(MAX_ANGLE_DEG[i], angles_deg[i]))
            target_rad = np.radians(clamped_deg)
            _current_target_rad[i] += (target_rad - _current_target_rad[i]) * SMOOTHING

    # set_joint_position_targets expects positions shaped (count,
    # len(joint_indices)) — (1, 6) here — one row per wrapped prim, hence
    # the [None, :] to add that leading dimension back.
    robot.set_joint_position_targets(_current_target_rad.copy()[None, :], joint_indices=joint_indices)

    if DIAG:
        _diag_frame_counter += 1
        if _diag_frame_counter >= DIAG_EVERY_N_FRAMES:
            _diag_frame_counter = 0
            actual = _as_numpy(robot.get_joint_positions())[0]
            actual_deg = [round(float(np.degrees(actual[i])), 1) for i in joint_indices]
            commanded_deg = [round(float(np.degrees(r)), 1) for r in _current_target_rad]
            print(f"[diag] latest decoded pot angles (deg): {_diag_last_angles_deg}  |  "
                  f"commanded target (deg): {commanded_deg}  |  "
                  f"actual robot joint positions (deg): {actual_deg}")


_update_sub = omni.kit.app.get_app().get_update_event_stream().create_subscription_to_pop(_on_update)

print("Potentiometer-driven 6-DOF arm control active.")

# To stop: run the following in the Script Editor:
#   _update_sub = None
#   ser.close()

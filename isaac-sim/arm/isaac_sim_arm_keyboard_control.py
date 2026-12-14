# isaac_sim_arm_keyboard_control.py
#
# Paste into Isaac Sim's Script Editor (Window > Script Editor) and press
# Run. Press Play in the viewport first so physics is active.
#
# Alternative to isaac_sim_arm_pot_control.py for testing without the
# Arduino wired up — don't run both at once, they'd fight over the same six
# joints every frame.
#
# Two keys per joint (increment / decrement, no modifier needed), plus one
# global reset:
#   G B  -> Revolute_1   (G: +10 deg, B: -10 deg)
#   H N  -> Revolute_2   (H: +10 deg, N: -10 deg)
#   J M  -> Revolute_3   (J: +10 deg, M: -10 deg)
#   K ,  -> Revolute_4   (K: +10 deg, , : -10 deg)
#   L .  -> Revolute_5   (L: +10 deg, . : -10 deg)
#   ; /  -> Revolute_6   (; : +10 deg, / : -10 deg)
#   V    -> recenter all six joints to their imported/home pose at once
#
# Deliberately NOT Q/W/E/R/A/S/D/F: those are Isaac Sim/Omniverse Kit's
# default viewport manipulator-tool hotkeys (Select/Move/Rotate/Scale) and,
# in Fly camera mode, camera-movement keys. carb.input's raw keyboard
# subscription (used below) still receives the key regardless, so the joint
# itself responds either way — but Kit's own hotkey layer ALSO fires on the
# same keypress, silently swapping the active viewport tool (or moving the
# camera) every time you nudge a joint. That's confusing at best, and if the
# robot happens to be selected, an accidental click-drag with Move/Rotate
# active could directly manipulate its transform outside of physics. Using
# keys Kit doesn't claim avoids all of that.
#
# Each key press nudges that joint's TARGET by a fixed step; the actual
# commanded position eases toward that target smoothly (same per-joint
# smoothing as the pot-control script) rather than snapping, to avoid the
# base-shake issue seen when a Target Position was changed in one jump.
#
# "Reset" (the V key) returns every joint to wherever it was when this
# script started (its imported/home pose), NOT literal 0 degrees — some
# joints' real ranges don't straddle 0 at all (always check your own
# confirmed MIN_ANGLE_DEG/MAX_ANGLE_DEG below rather than assume), and even
# for ones that do, the imported start pose is the safer "neutral" to
# return to. Also worth remembering: that "start pose" is whatever the
# joints' live physics positions actually were at the moment this script
# was run — if you run it while the arm is mid-flop (e.g. before a joint
# drive's Stiffness/Damping is set, see the README), "home" gets
# captured as that bad pose, not the true imported one. Stop, Play, and
# re-run this script fresh once the arm is actually holding its real
# position to fix that.
#
# Fill in the placeholders below before running. ROBOT_PRIM_PATH and the
# exact joint names need to match whatever this import actually produces —
# don't assume these carry over unchanged from an earlier test.

import numpy as np
import carb
import carb.input
import omni.appwindow
import omni.kit.app
import omni.timeline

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

# Joint names from the Stage tree, in joint-chain order. The values below
# are this package's own confirmed Isaac Sim 6.2 test — USD-mangled
# (tn__RevoluteN_n9) because at least one joint name still had a literal
# space in it (rather than getting cleanly converted to an underscore the
# way most imports produce — see the README's joint-naming note). Don't assume
# these carry over to your own import; confirm the real list directly
# instead of guessing:
#   print(robot.dof_names)
# (run that after the `robot = Articulation(...)` / `robot.initialize()`
# lines below, reusing the same robot object — no need to re-run the whole
# script just for this).
JOINT_NAMES = ["tn__Revolute1_n9", "tn__Revolute2_n9", "tn__Revolute3_n9",
               "tn__Revolute4_n9", "tn__Revolute5_n9", "tn__Revolute6_n9"]

# Safety clamp, degrees, same order as JOINT_NAMES — set these to YOUR
# joints' real limits as set in Fusion. The values below are this
# project's own confirmed limits (checked directly against Fusion's joint
# definitions, not just the exported URDF) for a 6-DOF arm
# (base-shoulder-arm-forearm-wrist-hand-thumb) — still worth verifying
# against your own model rather than assuming they carry over unchanged.
MIN_ANGLE_DEG = [-120.0, -190.0,    0.0,  -95.0, -120.0,    0.0]
MAX_ANGLE_DEG = [ 120.0,   10.0,  180.0,   95.0,  120.0,  100.0]

STEP_DEG = 10.0  # how much each decrement/increment key press moves the target

# How quickly each joint's commanded position catches up to its target,
# per frame. 1.0 = snap instantly (what caused the earlier shake).
SMOOTHING = 0.1

NUM_JOINTS = len(JOINT_NAMES)

# key_name -> (joint_index, "inc" | "dec")
# NOTE: carb.input's usual names for , . ; / are "COMMA", "PERIOD",
# "SEMICOLON", "SLASH" — if any of those don't respond, uncomment the
# debug print line near the keyboard callback below to find the actual
# names your install uses.
KEY_ACTIONS = {
    "G": (0, "inc"),  "B": (0, "dec"),
    "H": (1, "inc"),  "N": (1, "dec"),
    "J": (2, "inc"),  "M": (2, "dec"),
    "K": (3, "inc"),  "COMMA":     (3, "dec"),
    "L": (4, "inc"),  "PERIOD":    (4, "dec"),
    "SEMICOLON": (5, "inc"),  "SLASH": (5, "dec"),
}

RESET_KEY = "V"  # recenters ALL joints to their imported/home pose

# The Timeline stops at its default end time unless looping is on — set it
# here automatically rather than as a separate manual step.
omni.timeline.get_timeline_interface().set_looping(True)

def _as_numpy(x):
    """Defensive: handles a Warp array (wp.array) if this install's methods
    ever return one, in addition to a plain numpy array/list."""
    return x.numpy() if hasattr(x, "numpy") else np.asarray(x)


robot = Articulation(ROBOT_PRIM_PATH)
robot.initialize()  # requires the timeline to be playing

joint_indices = np.array([robot.get_dof_index(name) for name in JOINT_NAMES])

# get_joint_positions() returns shape (count, num_dof) — (1, 6) here, one
# row per wrapped prim (we only have one robot) — not a flat (6,) array.
# The [0] below drops that leading "how many robots" dimension.
_start_positions_rad = _as_numpy(robot.get_joint_positions())[0][joint_indices].astype(float)
_home_deg = list(np.degrees(_start_positions_rad))

print("Start joint positions (radians), Revolute_1..6 order:", list(_start_positions_rad))

# Current commanded (smoothed) position and current target, both in radians.
_current_target_rad = _start_positions_rad.copy()
_target_deg = list(_home_deg)


def _on_keyboard_event(event, *args):
    # getattr(..., event.input) rather than a bare .name: on at least one
    # confirmed install, event.input came through as a plain str already
    # (no .name attribute at all) rather than the usual enum-like object —
    # this works either way instead of assuming which your build does.
    key_name = getattr(event.input, "name", event.input)

    # Uncomment to discover the real name for a key that isn't responding:
    # if event.type == carb.input.KeyboardEventType.KEY_PRESS:
    #     print("key pressed:", key_name)

    if event.type != carb.input.KeyboardEventType.KEY_PRESS:
        return True

    if key_name == RESET_KEY:
        for i in range(NUM_JOINTS):
            _target_deg[i] = _home_deg[i]
        return True

    if key_name not in KEY_ACTIONS:
        return True

    joint_idx, action = KEY_ACTIONS[key_name]
    if action == "inc":
        _target_deg[joint_idx] = min(MAX_ANGLE_DEG[joint_idx], _target_deg[joint_idx] + STEP_DEG)
    elif action == "dec":
        _target_deg[joint_idx] = max(MIN_ANGLE_DEG[joint_idx], _target_deg[joint_idx] - STEP_DEG)

    return True


def _on_update(event):
    for i in range(NUM_JOINTS):
        target_rad = np.radians(_target_deg[i])
        _current_target_rad[i] += (target_rad - _current_target_rad[i]) * SMOOTHING

    # set_joint_position_targets expects positions shaped (count,
    # len(joint_indices)) — (1, 6) here — one row per wrapped prim, hence
    # the [None, :] to add that leading dimension back.
    robot.set_joint_position_targets(_current_target_rad.copy()[None, :], joint_indices=joint_indices)


_appwindow = omni.appwindow.get_default_app_window()
_input = carb.input.acquire_input_interface()
_keyboard = _appwindow.get_keyboard()
_keyboard_sub = _input.subscribe_to_keyboard_events(_keyboard, _on_keyboard_event)
_update_sub = omni.kit.app.get_app().get_update_event_stream().create_subscription_to_pop(_on_update)

print("Keyboard arm control active -- GB / HN / JM / K, / L. / ;/ for Revolute_1..6 "
      "(first letter = increment, second = decrement), V to recenter all joints.")

# To stop: run the following two lines in the Script Editor:
#   _input.unsubscribe_to_keyboard_events(_keyboard, _keyboard_sub)
#   _update_sub = None

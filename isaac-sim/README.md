# Isaac Sim 6.2: Fusion 360 Arm with Potentiometer Control

Model a 6-DOF arm in Fusion 360, bring it into NVIDIA Isaac Sim 6.2, and
move it with six potentiometers on an Arduino, or with the keyboard.

```
Six pots ──▶ Arduino (A0–A5) ──USB serial──▶ isaac_sim_arm_pot_control.py ──▶ arm in Isaac Sim
```

## What's here

```
isaac-sim/
├── README.md
├── fusion_tools/
│   ├── diagnose_joints.py            Fusion script: joint health check
│   ├── cleanup_ghost_joints.py       Fusion script: removes ghost joints
│   └── flatten_and_fix_urdf.py       run after export
└── arm/
    ├── firmware/potentiometer_arm_6dof/potentiometer_arm_6dof.ino
    ├── isaac_sim_arm_pot_control.py      arm follows six potentiometers
    └── isaac_sim_arm_keyboard_control.py arm from the keyboard, no hardware
```

**Status:** the arm scripts and sketch run on Isaac Sim 6.2 with a 6-DOF
Fusion arm, from the pots and from the keyboard.

## What you'll need

- NVIDIA Isaac Sim 6.2
- Fusion 360 with the `fusion2urdf` exporter, and Python 3 with
  `pip install xacrodoc`
- For pot control: an Arduino with six analog inputs (written for an
  Arduino UNO R4), six rotary potentiometers and the Arduino IDE
- A rule worth keeping: when something doesn't match, run the suggested
  `print(...)` and work from what it actually prints. Don't guess.

## Step 1: Fusion 360 to URDF

These steps turn a Fusion 360 design into a URDF that Isaac Sim 6.2 can import.

**Tools (once):**

- Fusion 360 with the `fusion2urdf` exporter (its add-in is called
  `URDF_Exporter`).
- Python 3 with `pip install xacrodoc`, for `flatten_and_fix_urdf.py`.

**In the design:**

- **Units: mm.** The exporter writes meshes in mm with a 0.001 scale. A
  design in another unit comes into Isaac Sim about 1000× too big or small.
- **One top-level component per rigid part**, bodies only.
- **Physical materials on every body** (Modify > Physical Material). Fusion
  works out each part's mass from them, the exporter writes it into the URDF,
  and Isaac Sim uses it when Default Density is `0.0`. Fusion's materials are
  solid, so lower the density of 3D-printed parts and of mixed-material parts
  (batteries, motors, boards) until Inspect > Properties shows the real mass.
- **Joint names without spaces.** A space comes through as a mangled name
  like `tn__Revolute1_n9`.
- **Child first, parent second** when you create each joint.

**Before export, check the joints.** `URDF_Exporter` crashes on a "ghost"
joint, one that has lost a part but still exists in the design.

1. Run [`fusion_tools/diagnose_joints.py`](fusion_tools/diagnose_joints.py)
   as a Fusion **script** (Utilities > Add-Ins > Scripts and Add-Ins, Scripts
   tab, **+**, Python, then paste the file in and Run). It lists every joint
   and marks any that are broken.
2. If it finds ghost joints, **save a backup of the design**, then run
   [`fusion_tools/cleanup_ghost_joints.py`](fusion_tools/cleanup_ghost_joints.py)
   the same way. It shows what it will delete and asks before it does.

**Export and flatten:**

1. Run `URDF_Exporter` and pick an export folder.
2. In a normal terminal (not inside Fusion):

   ```
   python flatten_and_fix_urdf.py /path/to/export_folder
   ```

   It flattens xacro output into one `.urdf` (a flat `.urdf` is used as it
   is) and rewrites the `package://` mesh paths to absolute paths. The result
   is `robot_isaac_ready.urdf`: import that one.

---

## Step 2: Import into Isaac Sim 6.2

Open **File > Import**, choose `robot_isaac_ready.urdf`, and use these
settings in the import dialog:

| Section | Setting | Value |
|---|---|---|
| Model | Default Density | `0.0` (use the masses from Fusion) |
| Colliders | Collision From Visuals | **On**, Collider Type **Convex Hull** |
| Colliders | Allow Self Collision | Off |
| Options | Base Type | **Fixed** (bolts the arm's base to the world) |
| Options | Add Reference to Stage | On |
| Options | Merge Mesh, Debug Mode | Off |

Add a ground with **Create > Physics > Ground Plane** if the stage has none.

**Select the Physics variant.** The 6.2 importer puts all the physics
(rigid bodies, joints, the Articulation Root) in a variant set called
`Physics` (`mujoco` / `none` / `physics` / `physx`) and may leave **no
variant selected**. The arm then has shapes only and won't move. Select the
arm's top prim, then in **Property > Variants** set Physics to `physx`.

**Finding the Articulation Root:** the arm scripts need its path. This lists every candidate on the stage (Script
Editor):

```python
import omni.usd
from pxr import UsdPhysics
stage = omni.usd.get_context().get_stage()
print([str(p.GetPath()) for p in stage.Traverse() if p.HasAPI(UsdPhysics.ArticulationRootAPI)])
```

If it prints an empty list, the Physics variant isn't selected (see above).

---

## Step 3: The arm

The arm follows six potentiometers read by an Arduino, or the keyboard when
no hardware is connected.

| File | What it does |
|---|---|
| [`arm/firmware/potentiometer_arm_6dof/potentiometer_arm_6dof.ino`](arm/firmware/potentiometer_arm_6dof/potentiometer_arm_6dof.ino) | Reads pots on A0–A5 and sends six angles per line at 115200 baud, about 50 times a second |
| [`arm/isaac_sim_arm_pot_control.py`](arm/isaac_sim_arm_pot_control.py) | Moves the six joints to follow the pots, each one smoothed |
| [`arm/isaac_sim_arm_keyboard_control.py`](arm/isaac_sim_arm_keyboard_control.py) | The same arm from the keyboard, no hardware |

Run only one of the two scripts at a time: they would fight over the same
joints.

**Hardware:** an Arduino with six analog inputs (the sketch was written for
an Arduino UNO R4) and six ordinary rotary potentiometers, not
spring-centred thumbsticks. Each pot: wiper to its analog pin, outer legs
to 5V and GND. A0 drives Revolute 1 (base), through to A5 for Revolute 6.
If a joint turns the wrong way, swap that pot's outer legs.

**Steps:**

1. Model and export the arm as in [Step 1](#step-1-fusion-360-to-urdf).
   Give every joint the limits the real arm has.
2. Import `robot_isaac_ready.urdf` as in [Step 2](#step-2-import-into-isaac-sim-62).
3. **Give every joint a position drive.** The 6.2 import dialog sets
   Stiffness and Damping to 0, so the arm flops. Select each joint in the
   Stage tree and, under Drive > Angular in the Property panel, set
   Stiffness `10000` and Damping `500` as a starting point.
4. Find the Articulation Root ([Step 2](#step-2-import-into-isaac-sim-62)) and the joint names, and put
   them in the script's `ROBOT_PRIM_PATH` and `JOINT_NAMES`. To list the
   names after `robot.initialize()`: `print(robot.dof_names)`.
5. Set `MIN_ANGLE_DEG` / `MAX_ANGLE_DEG` to your joint limits, the same in
   the script and in the sketch.
6. **Pots:** upload the sketch, close the Serial Monitor, set `SERIAL_PORT`
   in `isaac_sim_arm_pot_control.py`, press **Play**, then paste the script
   into the Script Editor and Run. It installs `pyserial` itself on the
   first run and turns timeline looping on.
7. **Keyboard:** press Play, then run `isaac_sim_arm_keyboard_control.py`
   and click the viewport.

   | Keys | Joint (+10° / −10°) |
   |---|---|
   | G / B | Revolute 1 |
   | H / N | Revolute 2 |
   | J / M | Revolute 3 |
   | K / , | Revolute 4 |
   | L / . | Revolute 5 |
   | ; / / | Revolute 6 |
   | V | All joints back to the pose they had when the script started |

**`SMOOTHING`** (0.1) sets how fast each joint catches up with its pot.
1.0 snaps straight to the new angle, which makes the base shake; smaller is
smoother and slower.

**If the arm moves wrongly:** a joint that sags or flops has no drive (step
3 above). If V resets to a sagging pose, the script was started while the arm was
flopping: Stop, Play, and run it again once the arm holds its pose.

## Troubleshooting

| Symptom | Check |
|---|---|
| Arm has shapes but nothing moves; a script finds no Articulation Root | Physics variant not selected: Property > Variants > Physics = `physx` ([Step 2](#step-2-import-into-isaac-sim-62)) |
| Joints sag or flop | No position drives: set Stiffness and Damping on each joint ([Step 3](#step-3-the-arm), step 3) |
| A joint name isn't found | Use the names `print(robot.dof_names)` lists. Mangled names (`tn__...`) mean a space in the Fusion joint name |
| Arm is about 1000× too big or small | The Fusion design wasn't in mm ([Step 1](#step-1-fusion-360-to-urdf)) |
| `URDF_Exporter` crashes | A ghost joint: run `diagnose_joints.py`, then `cleanup_ghost_joints.py` ([Step 1](#step-1-fusion-360-to-urdf)) |
| Arm falls through the floor | No ground (Create > Physics > Ground Plane), or Collision From Visuals was off |
| Can't open the port, `Access denied` | Another program has it, usually the Arduino Serial Monitor. Close it |
| Works, then stops after a minute or so | Windows USB power saving: Device Manager > Ports > the port > Properties > Power Management > untick "Allow the computer to turn off this device". Then reseat the USB cable |
| Keys do nothing | Click the viewport first |

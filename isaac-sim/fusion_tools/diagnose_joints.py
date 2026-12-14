"""
diagnose_joints.py

A throwaway Fusion 360 SCRIPT (not an add-in) that loops over every joint in
the design's root component and reports, for each one, whether occurrenceOne
and occurrenceTwo resolve correctly. Unlike URDF_Exporter, this keeps going
even when a joint is broken, so it tells you exactly which joint is bad and
what's null on it, instead of crashing on the first one.

How to run it:
  1. In Fusion 360: Utilities tab > Add-Ins > Scripts and Add-Ins (or Shift+S).
  2. Go to the "Scripts" tab (not Add-Ins), click the green "+" to create a
     new script, choose Python, give it any name.
  3. Fusion will open a code editor (or just creates a folder) — replace its
     contents with this file's contents, or just paste this file's path's
     content into the generated .py file, then Run.
  4. A message box will pop up with the report for every joint.
"""

import adsk.core
import adsk.fusion
import traceback


def describe_occurrence(label, occ):
    if occ is None:
        return f"  {label}: None  <-- this is the problem if this joint is the one that crashes"
    try:
        comp_name = occ.component.name
    except Exception as e:
        return f"  {label}: occurrence exists but .component failed ({e})"
    return f"  {label}: name='{occ.name}'  component='{comp_name}'"


def describe_geometry(label, geo):
    try:
        if geo is None:
            return f"  {label}: None"
        # geo is a JointGeometry/JointOrigin-like object; .origin is the point used
        try:
            pt = geo.origin.asArray()
            pt_str = f"({pt[0]:.4f}, {pt[1]:.4f}, {pt[2]:.4f})"
        except Exception:
            pt_str = "<no .origin>"
        return f"  {label}: origin={pt_str}"
    except Exception as e:
        return f"  {label}: ERROR reading ({e})"


def run(context):
    ui = None
    try:
        app = adsk.core.Application.get()
        ui = app.userInterface
        design = adsk.fusion.Design.cast(app.activeProduct)
        if not design:
            ui.messageBox("No active Fusion design found. Open your robot design first.")
            return

        root = design.rootComponent
        joints = root.joints

        lines = []
        lines.append(f"root.joints contains {joints.count} joint(s)\n")

        for i in range(joints.count):
            joint = joints.item(i)
            lines.append(f"--- Joint [{i}]: '{joint.name}' ---")

            try:
                jt_index = joint.jointMotion.jointType
                lines.append(f"  jointMotion.jointType index: {jt_index}  (0=Rigid, 1=Revolute, 2=Slider, ...)")
            except Exception as e:
                lines.append(f"  jointMotion: ERROR reading ({e})")

            try:
                lines.append(describe_occurrence("occurrenceOne", joint.occurrenceOne))
            except Exception as e:
                lines.append(f"  occurrenceOne: ERROR reading ({e})")

            try:
                lines.append(describe_occurrence("occurrenceTwo", joint.occurrenceTwo))
            except Exception as e:
                lines.append(f"  occurrenceTwo: ERROR reading ({e})")

            try:
                lines.append(describe_geometry("geometryOrOriginOne", joint.geometryOrOriginOne))
            except Exception as e:
                lines.append(f"  geometryOrOriginOne: ERROR reading ({e})")

            try:
                lines.append(describe_geometry("geometryOrOriginTwo", joint.geometryOrOriginTwo))
            except Exception as e:
                lines.append(f"  geometryOrOriginTwo: ERROR reading ({e})")

            lines.append("")

        report = "\n".join(lines)

        # messageBox has a practical length limit; fall back to the Text Commands
        # palette (View > Show Text Commands) if the report is long.
        if len(report) < 4000:
            ui.messageBox(report)
        else:
            text_palette = ui.palettes.itemById("TextCommands")
            if text_palette:
                text_palette.isVisible = True
                app.log(report)
                ui.messageBox("Report printed to the Text Commands palette (View > Show Text Commands).")
            else:
                ui.messageBox(report[:4000] + "\n\n...(truncated)")

    except Exception:
        if ui:
            ui.messageBox('Failed:\n{}'.format(traceback.format_exc()))

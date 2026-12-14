"""
cleanup_ghost_joints.py

A throwaway Fusion 360 SCRIPT that deletes joints whose occurrenceOne or
occurrenceTwo is None (the "ghost" joints that don't show up in the browser
tree's Joints folder but still exist in root.joints and crash URDF_Exporter).

SAVE A BACKUP OF YOUR DESIGN BEFORE RUNNING THIS. It shows you exactly which
joints it's about to delete and asks for confirmation before touching
anything, but deletion can't be undone by this script (Fusion's own Undo,
Ctrl/Cmd+Z, should still work immediately after if something looks wrong).

How to run it: same as diagnose_joints.py — Utilities > Add-Ins > Scripts and
Add-Ins (Shift+S) > Scripts tab > "+" > paste this in > Run.
"""

import adsk.core
import adsk.fusion
import traceback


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

        broken = []
        healthy = []
        for i in range(joints.count):
            joint = joints.item(i)
            occ1 = joint.occurrenceOne
            occ2 = joint.occurrenceTwo
            if occ1 is None or occ2 is None:
                broken.append(joint)
            else:
                healthy.append(joint)

        if not broken:
            ui.messageBox(
                "No ghost joints found — every joint in root.joints has both "
                "occurrences resolved. Nothing to delete."
            )
            return

        broken_names = "\n".join(f"  - {j.name}" for j in broken)
        healthy_names = "\n".join(f"  - {j.name}" for j in healthy) if healthy else "  (none)"

        confirm_msg = (
            f"Found {len(broken)} ghost joint(s) to delete:\n{broken_names}\n\n"
            f"These will be KEPT (both occurrences resolve fine):\n{healthy_names}\n\n"
            "Make sure you've saved a backup. Proceed with deleting the ghost joints?"
        )

        result = ui.messageBox(
            confirm_msg,
            "Confirm Ghost Joint Cleanup",
            adsk.core.MessageBoxButtonTypes.YesNoButtonType,
            adsk.core.MessageBoxIconTypes.WarningIconType,
        )

        if result != adsk.core.DialogResults.DialogYes:
            ui.messageBox("Cancelled. Nothing was deleted.")
            return

        deleted_count = 0
        failed = []
        for joint in broken:
            try:
                name = joint.name
                joint.deleteMe()
                deleted_count += 1
            except Exception as e:
                failed.append(f"{name}: {e}")

        summary = f"Deleted {deleted_count} ghost joint(s)."
        if failed:
            summary += "\n\nFailed to delete:\n" + "\n".join(failed)
        summary += f"\n\nroot.joints now contains {root.joints.count} joint(s)."

        ui.messageBox(summary)

    except Exception:
        if ui:
            ui.messageBox('Failed:\n{}'.format(traceback.format_exc()))

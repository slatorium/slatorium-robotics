#!/usr/bin/env python3
"""
flatten_and_fix_urdf.py

Run this right after Fusion's URDF_Exporter (fusion2urdf) finishes, from a
normal terminal (not inside Fusion). Requires: pip install xacrodoc

It automates the two manual steps from the Isaac Sim walkthrough:
  1. If the export gave you xacro files (<RobotName>.xacro + .trans +
     .gazebo + materials.xacro, no plain .urdf), flatten them into one
     fully-resolved .urdf using xacrodoc. If you already have a flat .urdf,
     this step is skipped and that file is used as-is.
  2. Rewrite every <mesh filename="package://...">  to an absolute path
     pointing at the actual meshes folder it finds, leaving
     scale="0.001 0.001 0.001" untouched.

Usage:
    python flatten_and_fix_urdf.py /path/to/export_folder
    python flatten_and_fix_urdf.py /path/to/export_folder --meshes-dir /explicit/path

Output: writes <export_folder>/robot_isaac_ready.urdf — that's the file to
feed to Isaac Sim's URDF importer.
"""
import argparse
import re
import sys
from pathlib import Path


def find_main_xacro(folder: Path):
    candidates = [p for p in folder.rglob("*.xacro") if "materials" not in p.name.lower()]
    return candidates[0] if candidates else None


def find_flat_urdf(folder: Path, out_name: str):
    candidates = [p for p in folder.rglob("*.urdf") if p.name != out_name]
    return candidates[0] if candidates else None


def find_meshes_dir(folder: Path):
    # Look for any "meshes" directory, preferring the one that actually
    # contains .stl files directly, including a nested subfolder like
    # meshes/mm_stl if that's where fusion2urdf put them.
    for p in sorted(folder.rglob("meshes")):
        if not p.is_dir():
            continue
        direct = list(p.glob("*.stl")) + list(p.glob("*.STL"))
        if direct:
            return p
        nested = list(p.rglob("*.stl")) + list(p.rglob("*.STL"))
        if nested:
            return nested[0].parent
    # fall back: any folder anywhere under export_folder that holds .stl files
    stl_files = list(folder.rglob("*.stl")) + list(folder.rglob("*.STL"))
    if stl_files:
        return stl_files[0].parent
    return None


def flatten_xacro(xacro_path: Path, out_urdf: Path):
    try:
        from xacrodoc import XacroDoc
    except ImportError:
        print("xacrodoc is not installed. Run: pip install xacrodoc", file=sys.stderr)
        sys.exit(1)
    doc = XacroDoc.from_file(str(xacro_path))
    doc.to_urdf_file(str(out_urdf))


MESH_PATTERN = re.compile(r'(<mesh\s+filename=")((?:package://)?[^"]+\.(?:stl|STL))(")')


def fix_mesh_paths(urdf_path: Path, meshes_dir: Path) -> int:
    text = urdf_path.read_text(encoding="utf-8")
    count = 0

    def repl(match):
        nonlocal count
        count += 1
        mesh_filename = Path(match.group(2)).name
        new_path = (meshes_dir / mesh_filename).resolve().as_posix()
        return f'{match.group(1)}{new_path}{match.group(3)}'

    fixed_text = MESH_PATTERN.sub(repl, text)
    urdf_path.write_text(fixed_text, encoding="utf-8")
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("export_folder", help="Folder fusion2urdf exported into")
    parser.add_argument("--meshes-dir", help="Override auto-detected meshes folder")
    args = parser.parse_args()

    folder = Path(args.export_folder).resolve()
    if not folder.is_dir():
        print(f"Not a folder: {folder}", file=sys.stderr)
        sys.exit(1)

    out_name = "robot_isaac_ready.urdf"
    out_urdf = folder / out_name

    flat = find_flat_urdf(folder, out_name)
    if flat:
        print(f"Found an existing flat URDF, using it as-is: {flat}")
        out_urdf.write_text(flat.read_text(encoding="utf-8"), encoding="utf-8")
    else:
        xacro = find_main_xacro(folder)
        if not xacro:
            print("Could not find a .xacro or .urdf file under that folder.", file=sys.stderr)
            sys.exit(1)
        print(f"Flattening xacro: {xacro} -> {out_urdf}")
        flatten_xacro(xacro, out_urdf)

    meshes_dir = Path(args.meshes_dir).resolve() if args.meshes_dir else find_meshes_dir(folder)
    if not meshes_dir:
        print(
            "Could not auto-detect a meshes folder containing .stl files.\n"
            "Re-run with --meshes-dir /path/to/meshes to point at it explicitly.",
            file=sys.stderr,
        )
        sys.exit(1)

    count = fix_mesh_paths(out_urdf, meshes_dir)
    print(f"Rewrote {count} mesh path(s) to point at: {meshes_dir}")
    print(f"Done. Import this into Isaac Sim: {out_urdf}")


if __name__ == "__main__":
    main()

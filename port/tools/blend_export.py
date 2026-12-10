#!/usr/bin/env python3
"""A Blender file's meshes as an FBX for the skin tools, with their textures as TGA and the bones' rest positions
(run with Blender's Python, the bpy module; wish of DevJunior, 10.12.2026: "Leon No Jacket.blend", a Resident Evil
Requiem model imported with RE-Mesh-Editor, for the vest costume):

    python3.11 -c "import bpy" ...   # bpy 4.5 on Python 3.11
    blend_export.py FILE.blend OUTDIR --meshes TacticalVest,BH_,RequiemHolster --images 40_00_TacticalVest,40_00_Props

Writes OUTDIR/model.fbx (the meshes whose object names contain one of --meshes, the face and the eyeballs for
placing, the armature; metres, z up, facing -y as the file has them), OUTDIR/bones.json (each bone's head in world
space) and each packed image whose name contains one of --images as OUTDIR/NAME.tga (Blender decodes the DDS).
skin_body_fbx.py takes them with --bind-json. Models and textures never go into the repository."""
import json
import os
import sys

import bpy
import numpy as np


def main(argv):
    import argparse
    ap = argparse.ArgumentParser()
    ap.add_argument("blend")
    ap.add_argument("out")
    ap.add_argument("--meshes", required=True)
    ap.add_argument("--images", default="")
    a = ap.parse_args(argv)
    os.makedirs(a.out, exist_ok=True)
    bpy.ops.wm.open_mainfile(filepath=a.blend)
    want = [k for k in a.meshes.split(",") if k] + ["Face_Mat", "Eyeball_L", "Eyeball_R"]
    for im in bpy.data.images:
        if any(k and k in im.name for k in a.images.split(",")):
            w, h = im.size
            px = np.array(im.pixels[:], dtype=np.float32).reshape(h, w, 4)[::-1]
            from PIL import Image
            Image.fromarray((np.clip(px, 0, 1) * 255 + 0.5).astype(np.uint8), "RGBA").save(
                os.path.join(a.out, os.path.splitext(im.name)[0] + ".tga"))
            print("image", im.name, w, h)
    rig = next(o for o in bpy.data.objects if o.type == "ARMATURE")
    json.dump({b.name: list(rig.matrix_world @ b.head_local) for b in rig.data.bones},
              open(os.path.join(a.out, "bones.json"), "w"))
    for o in list(bpy.data.objects):
        if (o.type == "MESH" and not any(k in o.name for k in want)) or o.type not in ("MESH", "ARMATURE"):
            bpy.data.objects.remove(o, do_unlink=True)
    for o in bpy.data.objects:
        o.hide_set(False)
        o.hide_viewport = False
    bpy.ops.export_scene.fbx(filepath=os.path.join(a.out, "model.fbx"), use_selection=False,
                             object_types={"ARMATURE", "MESH"}, axis_forward="-Y", axis_up="Z",
                             apply_unit_scale=False, global_scale=1.0, apply_scale_options="FBX_SCALE_NONE",
                             add_leaf_bones=False, bake_anim=False, use_armature_deform_only=False,
                             mesh_smooth_type="OFF")
    print("model.fbx and bones.json written")


if __name__ == "__main__":
    main(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])

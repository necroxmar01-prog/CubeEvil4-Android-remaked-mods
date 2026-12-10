#!/usr/bin/env python3
"""XNALara / XPS models (.mesh.ascii) for the FBX skin tools (wish of DevJunior, 10.12.2026: "utiliza el modelo que
te pase": Dante, an XPS model of Devil May Cry 3, mixed onto Leon's skin):

    skin_xps.py hair SKIN.drs OUT.drs --fbx MODEL.mesh.ascii ...   (skin_hair_fbx.py's options)
    skin_xps.py head SKIN.drs OUT.drs --fbx MODEL.mesh.ascii ...   (skin_head_fbx.py's options)
    skin_xps.py body SKIN.drs OUT.drs --fbx MODEL.mesh.ascii ...   (skin_body_fbx.py's options)
                    [--push MESH,...=DZ@TOP@FULL]                   (e.g. a pendant moved over a vest)
    skin_xps.py list MODEL.mesh.ascii                              (its meshes and bones)

The XPS model stands in for the FBX: its meshes by their names ("24_head_0.4_0_0" -> "head_Mat"; the eyes' mesh
split by side into "Eyeball_L"/"Eyeball_R"; --face NAME picks the face mesh, "head" by default, as "Face_Mat"), metres
with y up and +z ahead (the game's axes: millimetres, nothing turned), texture coordinates with v down (turned to the
FBX's v up), its bones renamed to the RE Engine's names skin_body_fbx.BASE knows (the rest count as their first
renamed ancestor). XPS meshes and their textures never go into the repository; only the paths given are read.
"""
import collections
import re
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))

# XPS (XNALara's generic names) -> the RE Engine bones skin_body_fbx.BASE maps onto Leon's skeleton
RENAME = {"root ground": "root", "root hips": "Hip", "pelvis": "Hip", "spine lower": "Spine_0",
          "spine middle": "Spine_1", "spine upper": "Spine_2", "head neck lower": "Neck_0",
          "head neck middle": "Neck_1", "head neck upper": "Head"}
for _side, _s in (("right", "R"), ("left", "L")):
    RENAME.update({"arm %s shoulder 1" % _side: _s + "_Arm_Clavicle", "arm %s shoulder 2" % _side: _s + "_Arm_Upper",
                   "arm %s elbow" % _side: _s + "_Arm_Lower", "arm %s wrist" % _side: _s + "_Arm_Hand",
                   "leg %s thigh" % _side: _s + "_Leg_Upper", "leg %s knee" % _side: _s + "_Leg_Lower",
                   "leg %s ankle" % _side: _s + "_Leg_Ankle", "leg %s toes" % _side: _s + "_Leg_Toe"})


class Model:
    def __init__(self, path):
        lines = Path(path).read_text(errors="replace").split("\n")
        it = iter(lines)

        def num():
            return next(it).split("#")[0].strip()
        self.bones = []
        for _ in range(int(num())):
            name = next(it).strip()
            par = int(num())
            pos = [float(v) for v in next(it).split()[:3]]
            self.bones.append((name, par, np.array(pos)))
        self.meshes = []
        for _ in range(int(num())):
            name = next(it).strip()
            uvl, nt = int(num()), int(num())
            tex = []
            for _t in range(nt):
                tex.append(next(it).strip())
                next(it)
            nv = int(num())
            P, N, UV = np.zeros((nv, 3)), np.zeros((nv, 3)), np.zeros((nv, 2))
            BI, BW = np.zeros((nv, 4), int), np.zeros((nv, 4))
            for v in range(nv):
                P[v] = [float(x) for x in next(it).split()[:3]]
                N[v] = [float(x) for x in next(it).split()[:3]]
                next(it)  # colour
                UV[v] = [float(x) for x in next(it).split()[:2]]
                for _u in range(uvl - 1):
                    next(it)
                bi = [int(x) for x in next(it).split()]
                bw = [float(x) for x in next(it).split()]
                k = min(4, len(bi), len(bw))
                BI[v, :k], BW[v, :k] = bi[:k], bw[:k]
            nf = int(num())
            F = np.array([[int(x) for x in next(it).split()[:3]] for _f in range(nf)], int).reshape(-1, 3)
            self.meshes.append(dict(name=name, tex=tex, P=P, N=N, UV=UV, BI=BI, BW=BW, F=F))

    @staticmethod
    def short(name):
        """'24_+Amulet|Amulet.chain_0.3_0_0' -> 'chain'; '27_hair1_0.2_0_0' -> 'hair1'; '7_eyeshadow' -> 'eyeshadow'."""
        n = re.sub(r"(_[\d.]+)+$", "", re.sub(r"^\d+_", "", name))
        return n.split("|")[-1].split(".")[-1]


def as_fbx(model, face="head"):
    """(meshes as skin_hair_fbx.meshes gives them, skins/parent/bind as skin_body_fbx.rig gives them)."""
    out, skins = {}, {}
    names = [RENAME.get(b[0], b[0]) for b in model.bones]
    seen = collections.Counter()
    for m in model.meshes:
        if m["name"].startswith("27_") and m["name"].split("_")[1].endswith("ref"):
            continue  # the reflection overlays
        key = model.short(m["name"])
        if m["name"].split("|")[0].endswith("+Weapon Hand Left") or "-Weapon" in m["name"]:
            continue  # the weapons in the hands and the other states
        P, N, F = m["P"] * 1000.0, m["N"], m["F"]
        T = np.stack([m["UV"][:, 0], 1.0 - m["UV"][:, 1]], 1)
        tris = np.stack([F, F, F], 2)
        seen[key] += 1
        if seen[key] > 1:
            key = "%s%d" % (key, seen[key])
        if key == "eyes":
            for side, sel in (("Eyeball_L", P[:, 0] > 0), ("Eyeball_R", P[:, 0] <= 0)):
                out[side] = (P[sel], np.zeros((0, 3, 3), int), N[sel], T[sel])
            continue
        mat = "Face_Mat" if key == face else key + "_Mat"
        out[mat] = (P, tris, N, T)
        cl = collections.defaultdict(lambda: ([], []))
        for v in range(len(P)):
            for b, w in zip(m["BI"][v], m["BW"][v]):
                if w > 0:
                    cl[names[b]][0].append(v)
                    cl[names[b]][1].append(w)
        skins[mat] = [(b, np.array(i), np.array(w)) for b, (i, w) in cl.items()]
    parent = {names[i]: names[b[1]] for i, b in enumerate(model.bones) if b[1] >= 0 and names[b[1]] != names[i]}
    bind = {}
    for i, b in enumerate(model.bones):
        bind.setdefault(names[i], b[2] * 1000.0)
    return out, (skins, parent, bind)


def push(fbx, spec):
    """--push MESH[,MESH...]=DZ@TOP@FULL[@DY] (the model's millimetres): those meshes forward by DZ (and up by DY)
    below height FULL, by nothing above TOP, smoothly between (a pendant over a vest, its chain still round the neck)."""
    names, _, rest = spec.partition("=")
    vals = [float(v) for v in rest.split("@")]
    dz, top, full = vals[:3]
    dy = vals[3] if len(vals) > 3 else 0.0
    for n in names.split(","):
        key = n if n in fbx else n + "_Mat"
        P, tris, N, T = fbx[key]
        k = np.clip((top - P[:, 1]) / max(top - full, 1e-6), 0, 1)
        k = k * k * (3 - 2 * k)
        P = P.copy()
        P[:, 2] += dz * k
        P[:, 1] += dy * k
        fbx[key] = (P, tris, N, T)
        print("push: %s up to %.0f forward, %.0f up" % (key, dz, dy))


def install(path, face="head", pushes=()):
    """The FBX tools read the XPS model where they read an FBX."""
    import skin_hair_fbx as H
    import skin_body_fbx as B
    fbx, rig = as_fbx(Model(path), face)
    for spec in pushes:
        push(fbx, spec)
    H.load_fbx = lambda p: ("xps", p)
    H.meshes = lambda root: dict(fbx)
    B.rig = lambda root: rig
    return fbx, rig


def main(argv):
    if not argv or argv[0] not in ("hair", "head", "body", "list"):
        raise SystemExit(__doc__)
    tool, rest = argv[0], argv[1:]
    if tool == "list":
        m = Model(rest[0])
        for x in m.meshes:
            print("%-50s %-12s %5d positions %5d triangles  %s" % (x["name"], m.short(x["name"]), len(x["P"]),
                                                                 len(x["F"]), x["tex"][:1]))
        fbx, (skins, parent, bind) = as_fbx(m)
        print("as FBX meshes:", ", ".join(sorted(fbx)))
        return
    face = "head"
    if "--face" in rest:
        k = rest.index("--face")
        face = rest[k + 1]
        rest = rest[:k] + rest[k + 2:]
    pushes = []
    while "--push" in rest:
        k = rest.index("--push")
        pushes.append(rest[k + 1])
        rest = rest[:k] + rest[k + 2:]
    path = rest[rest.index("--fbx") + 1]
    install(path, face, pushes)
    if tool == "hair":
        import skin_hair_fbx as H
        H.main(rest)
    elif tool == "head":
        import skin_head_fbx as HF
        HF.main(rest)
    else:
        import skin_body_fbx as B
        B.main(rest)


if __name__ == "__main__":
    main(sys.argv[1:])

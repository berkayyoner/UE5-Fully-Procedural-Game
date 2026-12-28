# blender -b --python refit_shirt.py -- shirt.json body.json braies_dump.json out_folder
# The linen shirt made again from itself as the game has it (AedirImportModels -ExportBody= -BodyMesh=SK_MedievalShirt
# -Full), with its skirt below the waist drawn in to hang along the hips and the tops of the thighs over the braies the
# body wears under it, instead of standing out straight from the chest and the seat like a bell.
# - Every point, UV, colour, way out and weight is kept as it is; only the skirt's points move, and only inward.
# - The skirt is drawn in to HIP_GAP_CM outside the braies, or BODY_GAP_CM off the skin where no braies lie under it,
#   fading in from the waist down; the move is spread over neighbours so the cloth moves as a sheet and its folds keep.
# - The sparser copy the cloth is simulated on (the ClothProxy section) moves with the shirt drawn over it.
# braies_dump.json holds the braies' cloth points and ways out at rest (from make_braies.py, in Blender's frame), so
# the skirt is laid over the braies as they are cut now.
import bpy, sys, json, os, math
import numpy as np
from mathutils import Vector, Matrix
from mathutils.kdtree import KDTree

argv = sys.argv[sys.argv.index("--") + 1:]
SHIRT, BODY, BRAIES, OUTDIR = (os.path.abspath(a) for a in argv[:4])
NAME = "MedievalShirt"

HIP_GAP_CM = 1.0          # cm the skirt hangs outside the braies
BODY_GAP_CM = 1.6         # and off the skin where there are no braies under it
DRAW_FROM_Z = 108.0       # the skirt is drawn in from this height of the body as made down
DRAW_FULL_Z = 100.0       # fully from this height down
NEAR_CM = 9.0             # a braies point further than this from the shirt is not under it
ARM_SHARE = 0.25          # points moved this much by the arms are the sleeves', left as they are
SPREAD_ROUNDS = 6         # rounds the move is spread over neighbours
LAY_ROUNDS = 4            # times it is drawn in and spread again, so the spread does not leave it short

d = json.load(open(SHIRT))
names = [b["name"] for b in d["bones"]]
P = np.array([v[:3] for v in d["verts"]], dtype=np.float64)
full = np.array(d["full"], dtype=np.float64)
N = full[:, 0:3]
SEC = full[:, 11].astype(int)
W = []
for v in d["verts"]:
    r = v[3:]
    w = {}
    for k in range(0, len(r), 2):
        w[int(r[k])] = w.get(int(r[k]), 0) + r[k + 1]
    t = sum(w.values()) or 1.0
    W.append({b: x / t for b, x in w.items()})
tris = np.array(d["tris"]).reshape(-1, 3)
sections = d["sections"]
proxy_sec = next((i for i, s in enumerate(sections) if s["slot"] == "ClothProxy"), -1)
tri_sec = np.zeros(len(tris), dtype=int)
for i, s in enumerate(sections):
    tri_sec[s["base_index"] // 3: s["base_index"] // 3 + s["tris"]] = i
ARM_BONES = {i for i, n in enumerate(names) if any(n.startswith(p) for p in ("clavicle", "upperarm", "lowerarm", "hand", "index", "middle", "ring", "pinky", "thumb"))}
arm = np.array([sum(x for b, x in w.items() if b in ARM_BONES) for w in W])
print("[refit] shirt: %d points (%d drawn, %d simulated), %d triangles" % (len(P), (SEC != proxy_sec).sum(), (SEC == proxy_sec).sum(), len(tris)))

# The skin and the braies at rest, in the game's frame.
body = json.load(open(BODY))
skin = np.array([v[:3] for v in body["verts"]], dtype=np.float64)
btris = np.array(body["tris"]).reshape(-1, 3)
sn = np.zeros_like(skin)
f = np.cross(skin[btris[:, 1]] - skin[btris[:, 0]], skin[btris[:, 2]] - skin[btris[:, 0]])
for k in range(3):
    np.add.at(sn, btris[:, k], f)
sn = -sn / (np.linalg.norm(sn, axis=1, keepdims=True) + 1e-12)   # the body is wound the other way round
bd = json.load(open(BRAIES))
bc = bd["cloth_count"]
braies = np.array(bd["co"][:bc]) * [1, -1, 1]
bn_raw = np.array(bd["nrm"][:bc]) * [1, -1, 1]

def tree_of(points):
    t = KDTree(len(points))
    for i, p in enumerate(points):
        t.insert(Vector(p), i)
    t.balance()
    return t
skin_tree = tree_of(skin)
braies_tree = tree_of(braies)
# The braies' outer face only, its way out the skin's way out under it.
bn = np.array([sn[skin_tree.find(Vector(p))[1]] for p in braies])

# Neighbours of each point over the triangles, in its own section.
nbrs = [set() for _ in range(len(P))]
for a, b, c in tris:
    nbrs[a].update((b, c)); nbrs[b].update((a, c)); nbrs[c].update((a, b))
# Points at the same place (split at seams of the UVs) move as one.
key = {}
for i, p in enumerate(P):
    key.setdefault((SEC[i], round(p[0], 3), round(p[1], 3), round(p[2], 3)), []).append(i)
for group in key.values():
    for i in group:
        nbrs[i].update(j for j in group if j != i)

def gap_and_way(p):
    # How far a point stands outside what it hangs over, the way out there, and the gap it should keep.
    _, j, dist = braies_tree.find(Vector(p))
    if dist < NEAR_CM:
        way = bn[j]
        return float(np.dot(p - braies[j], way)), way, HIP_GAP_CM
    _, j, _ = skin_tree.find(Vector(p))
    return float(np.dot(p - skin[j], sn[j])), sn[j], BODY_GAP_CM

def smooth(x, a, b):
    t = min(max((x - a) / (b - a), 0.0), 1.0)
    return t * t * (3 - 2 * t)

drawn = (SEC != proxy_sec)
share = np.array([(1.0 - smooth(p[2], DRAW_FULL_Z, DRAW_FROM_Z)) * (1.0 - smooth(arm[i], ARM_SHARE * 0.5, ARM_SHARE)) for i, p in enumerate(P)])
def report(label, Q):
    bands = {}
    for i in np.nonzero(drawn & (share > 0.5))[0]:
        g, _, _ = gap_and_way(Q[i])
        bands.setdefault(int((Q[i][2] - 93.7) // 8), []).append(g)
    print("[refit] %s: %s" % (label, "; ".join("%+d..%+d cm from the pelvis: middle %.1f, nine in ten %.1f, most %.1f" % (k * 8, k * 8 + 8, np.median(v), np.percentile(v, 90), max(v)) for k, v in sorted(bands.items(), reverse=True))))
report("before, off what it hangs over", P)

Q = P.copy()
for lay in range(LAY_ROUNDS):
    move = np.zeros_like(Q)
    for i in np.nonzero(drawn & (share > 0.0))[0]:
        g, way, keep = gap_and_way(Q[i])
        if g > keep:
            move[i] = -way * (g - keep) * share[i]
    for _ in range(SPREAD_ROUNDS):
        nxt = move.copy()
        for i in np.nonzero(drawn)[0]:
            if nbrs[i]:
                nb = [j for j in nbrs[i] if drawn[j]]
                if nb:
                    nxt[i] = move[i] * 0.5 + move[nb].mean(0) * 0.5
        move = nxt
    Q[drawn] += move[drawn]
    # Never in closer than it should keep: what the spread pulled too far comes back out.
    for i in np.nonzero(drawn & (share > 0.0))[0]:
        g, way, keep = gap_and_way(Q[i])
        if g < keep and g < float(gap_and_way(P[i])[0]):
            Q[i] += way * (min(keep, gap_and_way(P[i])[0]) - g)
report("after", Q)
moved = np.linalg.norm(Q - P, axis=1)
print("[refit] drawn in: %d points moved over 0.5 cm, most %.1f cm" % ((moved[drawn] > 0.5).sum(), moved[drawn].max()))

# The simulated copy moves as the shirt drawn nearest each of its points does.
draw_idx = np.nonzero(drawn)[0]
draw_tree = tree_of(P[draw_idx])
for i in np.nonzero(~drawn)[0]:
    found = draw_tree.find_n(Vector(P[i]), 6)
    wsum = 0.0
    acc = np.zeros(3)
    for _, j, dist in found:
        w = 1.0 / max(dist, 0.05)
        acc += (Q[draw_idx[j]] - P[draw_idx[j]]) * w
        wsum += w
    Q[i] = P[i] + acc / max(wsum, 1e-9)
pm = np.linalg.norm(Q - P, axis=1)[~drawn]
print("[refit] the simulated copy: %d points moved over 0.5 cm, most %.1f cm" % ((pm > 0.5).sum(), pm.max() if len(pm) else 0.0))

# ---- the shirt made again in Blender's frame (Y the other way), welded where the game split it at UV seams
FLIP = np.array([1.0, -1.0, 1.0])
bpy.ops.wm.read_factory_settings(use_empty=True)
weld = {}
verts_out = []
index_of = np.zeros(len(P), dtype=int)
for i in range(len(P)):
    k = (SEC[i], round(Q[i][0], 4), round(Q[i][1], 4), round(Q[i][2], 4))
    if k not in weld:
        weld[k] = len(verts_out)
        verts_out.append(i)
    index_of[i] = weld[k]
faces = [tuple(index_of[t]) for t in tris]
keep_faces = [fi for fi, fc in enumerate(faces) if len(set(fc)) == 3]
me = bpy.data.meshes.new(NAME)
me.from_pydata([tuple(Q[i] * FLIP) for i in verts_out], [], [faces[fi] for fi in keep_faces])
# Mirrored into Blender's frame the game's winding already faces out (the game's frame is the other hand).
me.update()
me.uv_layers.new(name="UVMap")
me.uv_layers.new(name="UVMap1")
me.color_attributes.new(name="Col", type="BYTE_COLOR", domain="CORNER")
# Fetched only once all are made: making a layer moves the others, and a handle taken before points at the old place.
uv0 = me.uv_layers["UVMap"]
uv1 = me.uv_layers["UVMap1"]
col = me.color_attributes["Col"]
normals = []
for poly, fi in zip(me.polygons, keep_faces):
    corners = tris[fi]
    for loop_index in poly.loop_indices:
        vi = me.loops[loop_index].vertex_index
        src = next(c for c in corners if index_of[c] == vi)
        uv0.data[loop_index].uv = (full[src, 3], 1.0 - full[src, 4])
        uv1.data[loop_index].uv = (full[src, 5], 1.0 - full[src, 6])
        col.data[loop_index].color = (full[src, 7] / 255.0, full[src, 8] / 255.0, full[src, 9] / 255.0, full[src, 10] / 255.0)
        normals.append(tuple(N[src] * FLIP))
me.normals_split_custom_set(normals)
obj = bpy.data.objects.new(NAME, me)
bpy.context.scene.collection.objects.link(obj)
for s in sections:
    mat = bpy.data.materials.get(s["slot"]) or bpy.data.materials.new(s["slot"])
    me.materials.append(mat)
for poly, fi in zip(me.polygons, keep_faces):
    poly.material_index = int(tri_sec[fi])
print("[refit] made: %d points, %d faces (%d without area left out)" % (len(me.vertices), len(me.polygons), len(faces) - len(keep_faces)))

# The skeleton the shirt is on, as make_braies.py makes it.
arm_data = bpy.data.armatures.new("Armature")
arm_obj = bpy.data.objects.new("Armature", arm_data)
bpy.context.scene.collection.objects.link(arm_obj)
bpy.context.view_layer.objects.active = arm_obj
bpy.ops.object.mode_set(mode="EDIT")
ebs = {}
def fl(v):
    return Vector((v[0], -v[1], v[2]))
for bi, b in enumerate(d["bones"]):
    m = b["m"]
    pos = fl(m[12:15])
    x, y, z = fl(m[0:3]), -fl(m[4:7]), fl(m[8:11])
    eb = arm_data.edit_bones.new(b["name"])
    eb.head = pos
    eb.tail = pos + y * 5.0
    ebs[bi] = (eb, x, y, z, pos)
    if b["parent"] >= 0:
        eb.parent = ebs[b["parent"]][0]
for eb, x, y, z, pos in ebs.values():
    eb.matrix = Matrix(((x[0], y[0], z[0], pos[0]), (x[1], y[1], z[1], pos[1]), (x[2], y[2], z[2], pos[2]), (0, 0, 0, 1)))
    eb.length = 5.0
bpy.ops.object.mode_set(mode="OBJECT")
groups = {}
for out_i, src in enumerate(verts_out):
    for b, w in W[src].items():
        if w <= 0.0:
            continue
        g = groups.get(b)
        if g is None:
            g = groups[b] = obj.vertex_groups.new(name=names[b])
        g.add([out_i], w, "REPLACE")
print("[refit] weighted to %d bones" % len(groups))
obj.parent = arm_obj
mod = obj.modifiers.new("Armature", "ARMATURE")
mod.object = arm_obj

os.makedirs(OUTDIR, exist_ok=True)
bpy.ops.object.select_all(action="DESELECT")
arm_obj.select_set(True)
obj.select_set(True)
bpy.context.view_layer.objects.active = arm_obj
bpy.context.scene.unit_settings.system = "METRIC"
bpy.context.scene.unit_settings.scale_length = 0.01
out_fbx = os.path.join(OUTDIR, "SK_%s.fbx" % NAME)
bpy.ops.export_scene.fbx(filepath=out_fbx, use_selection=True, object_types={"ARMATURE", "MESH"}, global_scale=1.0, apply_unit_scale=True, apply_scale_options="FBX_SCALE_NONE", axis_forward="-Y", axis_up="Z", bake_space_transform=False, use_mesh_modifiers=False, mesh_smooth_type="FACE", add_leaf_bones=False, primary_bone_axis="Y", secondary_bone_axis="X", use_armature_deform_only=False, armature_nodetype="NULL", bake_anim=False, colors_type="LINEAR")
np.save(os.path.join(OUTDIR, "moved.npy"), Q - P)
print("[refit] wrote %s" % out_fbx)

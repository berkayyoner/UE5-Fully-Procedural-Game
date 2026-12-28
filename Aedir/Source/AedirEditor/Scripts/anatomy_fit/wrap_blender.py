# Blender (headless): wrap the anatomy points from the old body onto the H body with a Surface Deform modifier.
# blender -b -P wrap_blender.py -- <dir> <points.npy in old bind> <out.npy> [falloff]
# The old body is the bound target; the H body is the same topology as a shape key, raised to 1 after binding, so the
# anatomy follows the skin's change of shape region by region (every point keeps its place relative to the nearby skin).
import bpy, sys, json, numpy as np
argv = sys.argv[sys.argv.index("--") + 1:]
D, PIN, POUT = argv[0], argv[1], argv[2]
FALLOFF = float(argv[3]) if len(argv) > 3 else 4.0
bpy.ops.wm.read_factory_settings(use_empty=True)
def body_json(p):
    d = json.load(open(p)); V = np.array([v[:3] for v in d["verts"]], float); T = np.array(d["tris"]).reshape(-1, 3)
    return V, T
Vo, To = body_json(f"{D}/oldbody.json")
Vn, _ = body_json(f"{D}/body.json")
me = bpy.data.meshes.new("SkinOld"); me.from_pydata(Vo.tolist(), [], To.tolist()); me.validate(); me.update()
body = bpy.data.objects.new("Skin", me); bpy.context.scene.collection.objects.link(body)
body.shape_key_add(name="Basis"); kb = body.shape_key_add(name="H")
kb.data.foreach_set("co", Vn.astype(np.float32).ravel()); kb.value = 0.0
P = np.load(PIN)
am = bpy.data.meshes.new("Anat"); am.vertices.add(len(P)); am.vertices.foreach_set("co", P.astype(np.float32).ravel()); am.update()
anat = bpy.data.objects.new("Anat", am); bpy.context.scene.collection.objects.link(anat)
mod = anat.modifiers.new("Wrap", "SURFACE_DEFORM"); mod.target = body; mod.falloff = FALLOFF
bpy.context.view_layer.objects.active = anat
with bpy.context.temp_override(object=anat, active_object=anat):
    bpy.ops.object.surfacedeform_bind(modifier="Wrap")
print("bound", mod.is_bound)
kb.value = 1.0
bpy.context.view_layer.update()
dg = bpy.context.evaluated_depsgraph_get(); ev = anat.evaluated_get(dg); em = ev.to_mesh()
out = np.zeros(len(em.vertices) * 3, np.float32); em.vertices.foreach_get("co", out); out = out.reshape(-1, 3)
ev.to_mesh_clear()
np.save(POUT, out.astype(np.float64))
d = np.linalg.norm(out - P, axis=1)
print("wrapped %d points, moved median %.2f p95 %.2f max %.2f cm" % (len(P), np.median(d), np.percentile(d, 95), d.max()))

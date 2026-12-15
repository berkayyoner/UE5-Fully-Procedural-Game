# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=rain_marks.py
# The wet marks the first drops of rain leave on dry ground (M_AedirRainMarks): a decal laid from above round the eye. The
# game draws every drop's mark into a texture that repeats over the land every TileCm (UAedirPrecipitationSubsystem), and
# this darkens and shines where that is marked, on ground and not on walls, fading out towards ReachCm from the eye.
import unreal

PATH = "/Game/Aedir/Materials"
NAME = "M_AedirRainMarks"
lib = unreal.MaterialEditingLibrary
# Bodies close by, which move under the marks and so take none: each a parameter Body<n> with where its feet stand from the
# eye, and how far out it reaches (nothing for none).
BODIES = 6
CLEAR = "".join("{ float D = length(Rel.xy - B%d.xy); if (D < B%d.w && Rel.z - B%d.z > 4.0 + 0.35 * D) return 0; }\n" % (i, i, i) for i in range(BODIES))
if unreal.EditorAssetLibrary.does_asset_exist(PATH + "/" + NAME):
    mat = unreal.load_asset(PATH + "/" + NAME)
    lib.delete_all_material_expressions(mat)
else:
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

def node(kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e

def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        unreal.log_warning("OUT not linked: %s -> %s.%s" % (a.get_name(), b.get_name(), pin))

world = node(unreal.MaterialExpressionWorldPosition, -1400, 0)
flat = node(unreal.MaterialExpressionComponentMask, -1200, 0, r=True, g=True, b=False, a=False)
tile = node(unreal.MaterialExpressionScalarParameter, -1200, 120, parameter_name="TileCm", default_value=2000.0)
share = node(unreal.MaterialExpressionDivide, -1050, 0)
turn = node(unreal.MaterialExpressionFrac, -900, 0)
marks = node(unreal.MaterialExpressionTextureSampleParameter2D, -750, 0, parameter_name="Marks",
             texture=unreal.load_asset("/Engine/EngineResources/Black"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR)
link(world, flat, "")
link(flat, share, "A")
link(tile, share, "B")
link(share, turn, "")
link(turn, marks, "UVs")

eye = node(unreal.MaterialExpressionCameraPositionWS, -1400, 300)
away = node(unreal.MaterialExpressionDistance, -1200, 300)
link(world, away, "A")
link(eye, away, "B")
reach = node(unreal.MaterialExpressionScalarParameter, -1200, 420, parameter_name="ReachCm", default_value=950.0)
strength = node(unreal.MaterialExpressionScalarParameter, -1200, 520, parameter_name="Strength", default_value=0.0)
rel = node(unreal.MaterialExpressionSubtract, -1200, 620)
link(world, rel, "A")
link(eye, rel, "B")
mask = node(unreal.MaterialExpressionCustom, -500, 200, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT1, description="OnGround",
            code="float3 N = cross(ddx(Rel), ddy(Rel));\nfloat Up = abs(N.z) / max(length(N), 1e-6);\n" + CLEAR + "return Mark * Strength * saturate((Up - 0.35) * 5.0) * saturate((1.0 - Away / Reach) * 3.0);")
pins = []
for n in ["Mark", "Rel", "Away", "Reach", "Strength"] + ["B%d" % i for i in range(BODIES)]:
    i = unreal.CustomInput()
    i.set_editor_property("input_name", n)
    pins.append(i)
mask.set_editor_property("inputs", pins)
link(marks, mask, "Mark", "R")
link(rel, mask, "Rel")
link(away, mask, "Away")
link(reach, mask, "Reach")
link(strength, mask, "Strength")
for i in range(BODIES):
    body = node(unreal.MaterialExpressionVectorParameter, -900, 750 + i * 120, parameter_name="Body%d" % i, default_value=unreal.LinearColor(0, 0, 0, 0))
    both = node(unreal.MaterialExpressionAppendVector, -650, 750 + i * 120)
    link(body, both, "A")
    link(body, both, "B", "A")
    link(both, mask, "B%d" % i)
dark = node(unreal.MaterialExpressionConstant3Vector, -300, 0, constant=unreal.LinearColor(0.004, 0.004, 0.004, 1))
shine = node(unreal.MaterialExpressionScalarParameter, -300, 100, parameter_name="Roughness", default_value=0.3)
lib.connect_material_property(dark, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(shine, "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.connect_material_property(mask, "", unreal.MaterialProperty.MP_OPACITY)
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_loaded_asset(mat)
unreal.log_warning("OUT [RainMarks] built")

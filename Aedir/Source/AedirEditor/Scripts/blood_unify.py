# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=blood_unify.py   (after anatomy.py)
# One look for blood everywhere, from blood_palette.py:
# - M_BloodDrop: a drop in the air, opaque and wet. M_BloodMist: the fine mist, the only blood that lets light through.
#   The game draws both on one mesh of drops drawn out along the way they fly (UAedirBloodSubsystem).
# - M_Blood_Splat: a stain where a drop landed, its decal drawn out along the way the drop came with a pointed tail on its
#   far end, the flatter it came the longer; fresh and wet as it lands, drying dark and dull from its edge in. The game
#   tells each stain in its decal colour when it landed (r), its own number (g), the share of its length that is its body
#   rather than its tail (b) and its width over its half length (a); DrySeconds is how long blood takes to dry.
# - M_AedirBloodSkin's bruises: no colour or sheen of their own, the skin under them tinted, so the skin keeps its own
#   roughness. A bruise's stage (0 fresh, 1 its darkest, 2 yellow) comes in the fourth output of its spot code; the tints
#   are parameters: reddish purple, deep purple-blue, greenish yellow.
import os
import sys
import unreal

try:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
except NameError:
    sys.path.insert(0, os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Source", "AedirEditor", "Scripts"))
import blood_palette as palette

lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
FOLDER = "/Game/Aedir/Materials"

# How a bruise tints the skin under it: fresh, at its darkest, and turned yellow (multiplies the skin's own colour).
BRUISE_FRESH_TINT = unreal.LinearColor(0.55, 0.22, 0.36, 1.0)
BRUISE_DEEP_TINT = unreal.LinearColor(0.2, 0.15, 0.38, 1.0)
BRUISE_OLD_TINT = unreal.LinearColor(0.85, 0.9, 0.4, 1.0)


def node(mat, kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        unreal.log_error("OUT could not link %s to %s.%s" % (a.get_name(), b.get_name(), pin))


def shape(mat, x, y, line, kind=unreal.CustomMaterialOutputType.CMOT_FLOAT1, **pins):
    code = node(mat, unreal.MaterialExpressionCustom, x, y)
    inputs = []
    for name in pins:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        inputs.append(pin)
    code.set_editor_property("inputs", inputs)
    code.set_editor_property("output_type", kind)
    code.set_editor_property("code", line)
    for name, e in pins.items():
        link(e, code, name)
    return code


def colour(mat, x, y, value):
    return node(mat, unreal.MaterialExpressionConstant3Vector, x, y, constant=value)


def number(mat, x, y, value):
    return node(mat, unreal.MaterialExpressionConstant, x, y, r=value)


def fresh_material(name):
    path = "%s/%s" % (FOLDER, name)
    if assets.does_asset_exist(path):
        mat = unreal.load_asset(path)
        lib.delete_all_material_expressions(mat)
        return mat
    return tools.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())


def save(asset):
    assets.save_loaded_asset(asset)
    unreal.log_warning("OUT saved %s" % asset.get_path_name())


# ---- a drop in the air
drop = fresh_material("M_BloodDrop")
drop.set_editor_property("blend_mode", unreal.BlendMode.BLEND_OPAQUE)
lib.connect_material_property(colour(drop, -400, 0, palette.DROP), "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(number(drop, -400, 150, palette.DROP_ROUGHNESS), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.connect_material_property(number(drop, -400, 250, palette.DROP_SPECULAR), "", unreal.MaterialProperty.MP_SPECULAR)
lib.recompile_material(drop)
save(drop)

# ---- the mist
mist = fresh_material("M_BloodMist")
mist.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
mist.set_editor_property("translucency_lighting_mode", unreal.TranslucencyLightingMode.TLM_VOLUMETRIC_NON_DIRECTIONAL)
lib.connect_material_property(colour(mist, -400, 0, palette.FRESH), "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(number(mist, -400, 150, palette.FRESH_ROUGHNESS), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.connect_material_property(number(mist, -400, 250, palette.MIST_OPACITY), "", unreal.MaterialProperty.MP_OPACITY)
lib.recompile_material(mist)
save(mist)

# ---- a stain where a drop landed, and a pool where drops ran together (blood_splat.py, which can also be run alone)
import blood_splat

# ---- bruises on the skin: the skin itself tinted, nothing of their own over it
blood = unreal.load_asset(FOLDER + "/M_AedirBloodSkin")
mine = [e for e in unreal.ObjectIterator(unreal.MaterialExpression) if e.get_typed_outer(unreal.Material) == blood]
by_name = {e.get_name(): e for e in mine}
spots = by_name["MaterialExpressionCustom_0"]
code = str(spots.get_editor_property("code"))
NEW_SPOT = "? saturate((1.0 - length(Q) / (W.w * (0.8 + 0.4 * Noise))) * 2.5) * saturate(D.x) * (0.8 + 0.3 * Noise)"
# The spot's shape, whatever an earlier run left it as.
spot_at = code.find("float Spot = IsBruise > 0")
spot_line = code.find("\n", code.find("? ", spot_at))
code = code[:code.find("? ", spot_at)] + NEW_SPOT + code[spot_line:]
for old, new in (
                 ("float Bruised = 0;\n", "float Bruised = 0;\nfloat Stage = 0;\n"),
                 ("    Dry += max(D.y,", "    Dry += (1.0 - IsBruise) * max(D.y,"),
                 ("    Bruised += IsBruise * Here;\n", "    Bruised += IsBruise * Here;\n    Stage += IsBruise * D.y * Here;\n"),
                 ("return float4(Mask, Weight > 0 ? Dry / Weight : 0, Weight > 0 ? Bruised / Weight : 0, 0);",
                  "return float4(Mask, Weight > 0 ? Dry / Weight : 0, Weight > 0 ? Bruised / Weight : 0, Bruised > 0 ? Stage / Bruised : 0);")):
    if new in code:
        continue
    if code.count(old) != 1:
        unreal.log_error("OUT the blood's code has no %s" % old.strip())
    code = code.replace(old, new)
spots.set_editor_property("code", code)
bruised = by_name["MaterialExpressionComponentMask_2"]
# The bruise's own colour and sheen are none: the blood's colour and sheen go to nothing where it is all bruise.
by_name["MaterialExpressionConstant3Vector_2"].set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
by_name["MaterialExpressionConstant3Vector_3"].set_editor_property("constant", unreal.LinearColor(0.0, 0.0, 0.0, 1.0))
by_name["MaterialExpressionConstant_2"].set_editor_property("r", 1.0)
old_tint = [e for e in mine if isinstance(e, unreal.MaterialExpressionCustom) and str(e.get_editor_property("code")).startswith("// The bruise's tint")]
old_sheen = [e for e in mine if isinstance(e, unreal.MaterialExpressionCustom) and str(e.get_editor_property("code")).startswith("// The blood's sheen")]
# Made by an earlier run: made again.
made = [e for e in mine if isinstance(e, unreal.MaterialExpressionSceneColor)
        or (isinstance(e, unreal.MaterialExpressionVectorParameter) and str(e.get_editor_property("parameter_name")).startswith("Bruise"))
        or (isinstance(e, unreal.MaterialExpressionComponentMask) and e.get_editor_property("a") and not e.get_editor_property("r"))]
for e in old_tint + old_sheen + made:
    lib.delete_material_expression(blood, e)
stage = node(blood, unreal.MaterialExpressionComponentMask, 400, 1700, r=False, g=False, b=False, a=True)
link(spots, stage, "")
behind = node(blood, unreal.MaterialExpressionSceneColor, 400, 1800)
young = node(blood, unreal.MaterialExpressionVectorParameter, 400, 1900, parameter_name="BruiseFreshTint", default_value=BRUISE_FRESH_TINT)
darkest = node(blood, unreal.MaterialExpressionVectorParameter, 400, 2000, parameter_name="BruiseDeepTint", default_value=BRUISE_DEEP_TINT)
old = node(blood, unreal.MaterialExpressionVectorParameter, 400, 2100, parameter_name="BruiseOldTint", default_value=BRUISE_OLD_TINT)
tint = shape(blood, 700, 1800,
             "// The bruise's tint over the skin, by its stage: fresh, darkest, yellow.\n"
             "float3 Tint = Stage < 1.0 ? lerp(Young, Darkest, Stage) : lerp(Darkest, Old, saturate(Stage - 1.0));\n"
             "return Behind.rgb * Tint * Bruised;",
             unreal.CustomMaterialOutputType.CMOT_FLOAT3, Stage=stage, Young=young, Darkest=darkest, Old=old, Behind=behind, Bruised=bruised)
lib.connect_material_property(tint, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
sheen = shape(blood, 700, 1650, "// The blood's sheen, none where it is all bruise.\nreturn %.3f * (1.0 - Bruised);" % palette.SPECULAR, Bruised=bruised)
lib.connect_material_property(sheen, "", unreal.MaterialProperty.MP_SPECULAR)
lib.recompile_material(blood)
save(blood)

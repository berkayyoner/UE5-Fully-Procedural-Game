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
lib.connect_material_property(colour(drop, -400, 0, palette.FRESH), "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(number(drop, -400, 150, palette.FRESH_ROUGHNESS), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.connect_material_property(number(drop, -400, 250, palette.SPECULAR), "", unreal.MaterialProperty.MP_SPECULAR)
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

# ---- a stain where a drop landed
STAIN_CODE = """
// UV.x runs along the decal's length (the way the drop went, its tail at the far end), UV.y across it.
float L = (UV.x * 2.0 - 1.0) * Way;
float A = UV.y * 2.0 - 1.0;
float Seed = DC.g * 61.0;
float Body = clamp(DC.b, 0.05, 1.0);
float Aspect = clamp(DC.a, 0.05, 1.0);
// The body: as wide as the drop spread, drawn out along its length, its edge scalloped where the blood was thrown on.
float C = -1.0 + Body;
float2 Q = float2((L - C) / Body, A);
float R = length(Q);
float Turn = atan2(Q.y, Q.x);
float Edge = 0.9 + 0.045 * sin(Turn * 7.0 + Seed) + 0.03 * sin(Turn * 13.0 + Seed * 2.1) + 0.02 * sin(Turn * 23.0 + Seed * 3.7);
float Spot = saturate((Edge - R) * 14.0);
// The tail past it, narrowing to a point, with a bead of blood at its end: only on a stain drawn out.
float Drawn = step(Body, 0.97);
float From = C + Body * 0.55;
float T = saturate((L - From) / max(1.0 - From, 0.001));
float Thin = 0.34 * pow(1.0 - T, 1.3) * step(From, L);
float Tail = saturate((Thin - abs(A + 0.05 * sin(L * 7.0 + Seed))) * 22.0) * Drawn;
float Bead = saturate((0.16 - length(float2((L - (1.0 - 0.2 * Aspect)) / Aspect, A))) * 22.0) * Drawn;
float Shape = max(Spot, max(Tail, Bead));
// Dried from the edge in, fast at first and then slowly.
float Rim = 1.0 - saturate((Edge - R) * 3.0);
float Dry = saturate(pow(saturate((Time - DC.r) / max(DrySeconds, 1.0)), 0.6) * (1.0 + 0.6 * Rim));
return float2(Shape, Dry);
"""
splat = unreal.load_asset(FOLDER + "/M_Blood_Splat")
lib.delete_all_material_expressions(splat)
splat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
splat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
uv = node(splat, unreal.MaterialExpressionTextureCoordinate, -1200, 0)
told = node(splat, unreal.MaterialExpressionDecalColor, -1200, 150)
clock = node(splat, unreal.MaterialExpressionTime, -1200, 300)
dries = node(splat, unreal.MaterialExpressionScalarParameter, -1200, 400, parameter_name="DrySeconds", default_value=270.0)
way = node(splat, unreal.MaterialExpressionScalarParameter, -1200, 500, parameter_name="TailWay", default_value=1.0)
stain = shape(splat, -900, 200, STAIN_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT2, UV=uv, Time=clock, DrySeconds=dries, Way=way)
pins = list(stain.get_editor_property("inputs"))
told_pin = unreal.CustomInput()
told_pin.set_editor_property("input_name", "DC")
pins.append(told_pin)
stain.set_editor_property("inputs", pins)
link(told, stain, "DC", "RGBA")
shaped = node(splat, unreal.MaterialExpressionComponentMask, -650, 100, r=True, g=False, b=False, a=False)
dried = node(splat, unreal.MaterialExpressionComponentMask, -650, 300, r=False, g=True, b=False, a=False)
link(stain, shaped, "")
link(stain, dried, "")
tone = node(splat, unreal.MaterialExpressionLinearInterpolate, -400, 0)
link(colour(splat, -650, -100, palette.FRESH), tone, "A")
link(colour(splat, -650, 0, palette.DRIED), tone, "B")
link(dried, tone, "Alpha")
dull = node(splat, unreal.MaterialExpressionLinearInterpolate, -400, 200)
link(number(splat, -650, 400, palette.FRESH_ROUGHNESS), dull, "A")
link(number(splat, -650, 500, palette.DRIED_ROUGHNESS), dull, "B")
link(dried, dull, "Alpha")
fade = node(splat, unreal.MaterialExpressionScalarParameter, -650, 600, parameter_name="Fade", default_value=1.0)
lifetime = node(splat, unreal.MaterialExpressionDecalLifetimeOpacity, -650, 700)
seen = shape(splat, -400, 500, "return saturate(S * F * Life);", S=shaped, F=fade, Life=lifetime)
lib.connect_material_property(tone, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(dull, "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.connect_material_property(number(splat, -400, 350, palette.SPECULAR), "", unreal.MaterialProperty.MP_SPECULAR)
lib.connect_material_property(seen, "", unreal.MaterialProperty.MP_OPACITY)
lib.recompile_material(splat)
save(splat)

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

# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script="make_linen_material.py <folder with the linen_textures.py maps, or keep to keep those imported>"
# Imports the linen maps (linen_textures.py) to /Game/Aedir/Cloth and builds M_AedirLinen, the worn undyed linen of the
# braies: the Cloth shading model (a soft sheen and a fuzz over it), two-sided, its hem's loose threads cut out (masked).
# What it reads of the garment itself (make_braies.py):
# - UV 0: round the body, one unit to every 44 cm (TileCm), the weave laid on it;
# - UV 1: how far the point is from its nearest stitching (cm, signed) and how far along that stitching (cm);
# - vertex colour: red worn pale, green stained, blue bent into wrinkles, alpha down the frayed strip under the hems.
# Every amount is a parameter; the game sets the main ones from the creature's tunables, the wet and the dirt from its
# cloth soil (cloth_soil.py).
# With a second argument "aged" and the folder of linen_textures_aged.py's maps it builds M_AedirLinenAged instead: the same
# garment and the same wet, dirt, blood and cuts, in coarse hand-woven linen gone yellow (Yellowing, Grime, WearAmount).
import os
import sys
import unreal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cloth_marks
import cloth_soil

SRC = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] != "keep" else ""
FOLDER = "/Game/Aedir/Cloth"
AGED = len(sys.argv) > 2 and sys.argv[2] == "aged"
NAME = "M_AedirLinenAged" if AGED else "M_AedirLinen"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def say(text):
    unreal.log_warning("OUT " + text)


# ---- the maps
MAPS = ("T_AedirLinenWeave_N", "T_AedirLinenWeave_M", "T_AedirLinenWorn_N", "T_AedirLinenWorn_M")
OWN = ("T_AedirLinenCoarse_N", "T_AedirLinenCoarse_M", "T_AedirLinenSlub_N", "T_AedirLinenSlub_M") if AGED else MAPS   # imported and saved by this run
if SRC:
    tasks = []
    for name in OWN:
        task = unreal.AssetImportTask()
        task.set_editor_property("filename", "%s/%s.png" % (SRC.rstrip("/\\"), name))
        task.set_editor_property("destination_path", FOLDER)
        task.set_editor_property("destination_name", name)
        task.set_editor_property("automated", True)
        task.set_editor_property("replace_existing", True)
        task.set_editor_property("save", False)
        tasks.append(task)
    tools.import_asset_tasks(tasks)
textures = {}
for name in MAPS + (OWN if AGED else ()):
    tex = unreal.load_asset("%s/%s" % (FOLDER, name))
    if not tex:
        say("missing %s" % name)
        raise SystemExit(1)
    if name in OWN:
        tex.set_editor_property("srgb", False)
        tex.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP if name.endswith("_N") else unreal.TextureCompressionSettings.TC_MASKS)
        assets.save_loaded_asset(tex)
    textures[name] = tex
    say("map %s %dx%d" % (name, tex.blueprint_get_size_x(), tex.blueprint_get_size_y()))

# ---- the material
path = FOLDER + "/" + NAME
# Built anew each time: an existing one is emptied and kept, so what points to it still does.
mat = unreal.load_asset(path) if assets.does_asset_exist(path) else None
if mat:
    cloth_soil.empty(mat)
else:
    mat = tools.create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_CLOTH)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
mat.set_editor_property("two_sided", True)
mat.set_editor_property("used_with_skeletal_mesh", True)
mat.set_editor_property("used_with_clothing", True)


def node(kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        say("could not link %s.%s to %s.%s" % (a.get_name(), out, b.get_name(), pin))


params = {}
row = [0]


def scalar(name, value):
    if name not in params:
        params[name] = node(unreal.MaterialExpressionScalarParameter, -1700, row[0] * 70, parameter_name=name, default_value=value, group="Linen")
        row[0] += 1
    return params[name]


def colour(name, r, g, b):
    if name not in params:
        params[name] = node(unreal.MaterialExpressionVectorParameter, -1700, row[0] * 70, parameter_name=name, default_value=unreal.LinearColor(r, g, b, 1.0), group="Linen")
        row[0] += 1
    return params[name]


def custom(x, y, out_type, code, pins):
    c = node(unreal.MaterialExpressionCustom, x, y)
    inputs = []
    for pin_name in pins:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", pin_name)
        inputs.append(pin)
    c.set_editor_property("inputs", inputs)
    c.set_editor_property("output_type", out_type)
    c.set_editor_property("code", code)
    return c


# Everything goes in through one set of attributes: the Cloth amount (the first custom data) has no pin of its own here.
mat.set_editor_property("use_material_attributes", True)
attrs = node(unreal.MaterialExpressionMakeMaterialAttributes, 200, 0)
lib.connect_material_property(attrs, "", unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)


def attrs_pin(source, names):
    for pin_name in names:
        if lib.connect_material_expressions(source, "", attrs, pin_name):
            return
    say("could not link %s to any of %s" % (source.get_name(), names))


# The shared inputs: the two UV sets and the vertex colour.
uv0 = node(unreal.MaterialExpressionTextureCoordinate, -2200, -600, coordinate_index=0)
uv1 = node(unreal.MaterialExpressionTextureCoordinate, -2200, -500, coordinate_index=1)
look = node(unreal.MaterialExpressionVertexColor, -2200, -400)
look4 = custom(-2000, -400, unreal.CustomMaterialOutputType.CMOT_FLOAT4, "return float4(RGB, A);", ["RGB", "A"])
link(look, look4, "RGB", "")
link(look, look4, "A", "A")

# Where each map is read: the weave at its own size, the wear at its, the broad blotches over the whole garment.
UV_CODE = "return UV * TileCm / max(SizeCm, 0.01) * float2(Aspect, 1.0);"
def uv_for(size_name, size_default, aspect_name, aspect_default, y):
    c = custom(-1400, y, unreal.CustomMaterialOutputType.CMOT_FLOAT2, UV_CODE, ["UV", "TileCm", "SizeCm", "Aspect"])
    link(uv0, c, "UV")
    link(scalar("TileCm", 44.0), c, "TileCm")
    link(scalar(size_name, size_default), c, "SizeCm")
    link(scalar(aspect_name, aspect_default), c, "Aspect")
    return c
weave_uv = uv_for("WeaveCm", 9.0, "WeaveAspect", 1.0, -900)
worn_uv = uv_for("WornCm", 16.0, "WornAspect", 1.414, -700)
macro_uv = uv_for("MacroCm", 70.0, "WornAspect", 1.414, -500)


def sample(param, tex, sampler, uv, y):
    s = node(unreal.MaterialExpressionTextureSampleParameter2D, -1100, y, parameter_name=param, texture=tex, sampler_type=sampler)
    link(uv, s, "UVs")
    return s
weave_n = sample("WeaveNormal", textures["T_AedirLinenCoarse_N" if AGED else "T_AedirLinenWeave_N"], unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, weave_uv, -900)
weave_m = sample("WeaveMasks", textures["T_AedirLinenCoarse_M" if AGED else "T_AedirLinenWeave_M"], unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, weave_uv, -650)
worn_n = sample("WornNormal", textures["T_AedirLinenWorn_N"], unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, worn_uv, -400)
worn_m = sample("WornMasks", textures["T_AedirLinenWorn_M"], unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, worn_uv, -150)
macro_m = sample("WornMasks", textures["T_AedirLinenWorn_M"], unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, macro_uv, 100)

# The stitching both colour and roughness read: a running stitch in two rows either side of each seam's fold.
STITCH = """
float d = abs(Seam.x);
float rowAt = abs(d - StitchOffsetCm);
float dash = frac(Seam.y / max(StitchCm, 0.01));
float inRow = 1.0 - smoothstep(StitchWidthCm * 0.5, StitchWidthCm, rowAt);
float stitch = inRow * smoothstep(0.04, 0.12, dash) * (1.0 - smoothstep(0.58, 0.68, dash));
"""
COLOUR = STITCH + """
float w = (WeaveM.r - 0.5) * 2.0;
float m = (WornM.r - 0.5) * 2.0;
float b = (Macro.b - 0.5) * 2.0;
float3 c = Tint.rgb * (1.0 + w * WeaveContrast) * (1.0 + m * MottleContrast) * (1.0 + b * MacroContrast);
c *= lerp(1.0, WeaveM.b, WeaveOcclusion);
float lum = dot(c, float3(0.3, 0.59, 0.11));
float wear = saturate(Look.r * WearAmount * (0.6 + 0.8 * WornM.r));
c = lerp(c, lerp(float3(lum, lum, lum), c, 0.55) * WearLighten, wear);
float stain = saturate(Look.g * StainAmount * (0.55 + 0.9 * Macro.b + 0.4 * m));
stain = smoothstep(0.1, 0.9, stain);
c *= lerp(float3(1.0, 1.0, 1.0), StainTint.rgb, stain);
float fold = 1.0 - smoothstep(0.0, SeamShadeCm, d);
c *= 1.0 - SeamShade * fold;
c = lerp(c, StitchTint.rgb * (1.0 + w * 0.4), stitch);
if (DebugLook > 0.5) { c = DebugLook > 1.5 ? float3(saturate(1.0 - d), stitch, Look.a) : Look.rgb; }
return c;
"""
col = custom(-500, -800, unreal.CustomMaterialOutputType.CMOT_FLOAT3, COLOUR,
             ["Tint", "WeaveM", "WornM", "Macro", "Look", "Seam", "WeaveContrast", "MottleContrast", "MacroContrast", "WeaveOcclusion", "WearAmount", "WearLighten",
              "StainAmount", "StainTint", "SeamShade", "SeamShadeCm", "StitchTint", "StitchCm", "StitchWidthCm", "StitchOffsetCm", "DebugLook"])
link(colour("Tint", 0.58, 0.53, 0.415), col, "Tint")
link(weave_m, col, "WeaveM", "RGB")
link(worn_m, col, "WornM", "RGB")
link(macro_m, col, "Macro", "RGB")
link(look4, col, "Look")
link(uv1, col, "Seam")
for name, value in (("WeaveContrast", 0.55), ("MottleContrast", 0.18), ("MacroContrast", 0.10), ("WeaveOcclusion", 0.35), ("WearAmount", 0.8), ("WearLighten", 1.07),
                    ("StainAmount", 0.9), ("SeamShade", 0.14), ("SeamShadeCm", 0.3), ("StitchCm", 0.5), ("StitchWidthCm", 0.09), ("StitchOffsetCm", 0.3), ("DebugLook", 0.0)):
    link(scalar(name, value), col, name)
link(colour("StainTint", 0.80, 0.70, 0.52), col, "StainTint")
link(colour("StitchTint", 0.70, 0.66, 0.55), col, "StitchTint")


# The weave's relief, the creases of old linen over it and deeper where the cloth bends, the thread standing at a stitch.
NORMAL = STITCH + """
float2 slope = WeaveN.xy * WeaveRelief + WornN.xy * (CreaseRelief + Look.b * WrinkleRelief);
return normalize(float3(slope, max(WeaveN.z, 0.2)));
"""
nrm = custom(-500, -300, unreal.CustomMaterialOutputType.CMOT_FLOAT3, NORMAL, ["WeaveN", "WornN", "Look", "Seam", "WeaveRelief", "CreaseRelief", "WrinkleRelief", "StitchCm", "StitchWidthCm", "StitchOffsetCm"])
link(weave_n, nrm, "WeaveN", "RGB")
link(worn_n, nrm, "WornN", "RGB")
link(look4, nrm, "Look")
link(uv1, nrm, "Seam")
for name, value in (("WeaveRelief", 1.0), ("CreaseRelief", 0.6), ("WrinkleRelief", 1.8), ("StitchCm", 0.5), ("StitchWidthCm", 0.09), ("StitchOffsetCm", 0.3)):
    link(scalar(name, value), nrm, name)
attrs_pin(nrm, ("Normal",))

# Dull, a little duller where worn, the stitches' thread a little smoother.
ROUGH = STITCH + """
return saturate(Roughness + (WeaveM.g - 0.83) * RoughContrast + (WornM.g - 0.8) * RoughContrast * 0.5 + Look.r * 0.04 - stitch * 0.08);
"""
rough = custom(-500, 100, unreal.CustomMaterialOutputType.CMOT_FLOAT1, ROUGH, ["WeaveM", "WornM", "Look", "Seam", "Roughness", "RoughContrast", "StitchCm", "StitchWidthCm", "StitchOffsetCm"])
link(weave_m, rough, "WeaveM", "RGB")
link(worn_m, rough, "WornM", "RGB")
link(look4, rough, "Look")
link(uv1, rough, "Seam")
for name, value in (("Roughness", 0.86), ("RoughContrast", 1.6), ("StitchCm", 0.5), ("StitchWidthCm", 0.09), ("StitchOffsetCm", 0.3)):
    link(scalar(name, value), rough, name)


# The fuzz: loose fibres standing off the threads catch the light at a glance, more where it is worn.
FUZZ = "return FuzzTint.rgb * (1.0 + Look.r * 0.25) * (0.85 + 0.3 * WeaveM.r);"
fuzz = custom(-500, 300, unreal.CustomMaterialOutputType.CMOT_FLOAT3, FUZZ, ["FuzzTint", "Look", "WeaveM"])
link(colour("FuzzTint", 0.62, 0.58, 0.50), fuzz, "FuzzTint")
link(look4, fuzz, "Look")
link(weave_m, fuzz, "WeaveM", "RGB")

CLOTH = "return saturate(Fuzz * (1.0 + Look.r * WornFuzz));"
cloth = custom(-500, 450, unreal.CustomMaterialOutputType.CMOT_FLOAT1, CLOTH, ["Fuzz", "Look", "WornFuzz"])
link(scalar("Fuzz", 0.55), cloth, "Fuzz")
link(look4, cloth, "Look")
link(scalar("WornFuzz", 0.5), cloth, "WornFuzz")
if AGED:
    # Age: the slubs and uneven threads seen from a few steps off, the linen gone yellow in uneven patches, sweat in the band,
    # grime where he sits, between the thighs and along the hems. The place is the garment's own as made (left +X, front +Y).
    slub_uv = uv_for("SlubCm", 40.0, "WeaveAspect", 1.0, 1700)
    slub_n = sample("SlubNormal", textures["T_AedirLinenSlub_N"], unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL, slub_uv, 1700)
    slub_m = sample("SlubMasks", textures["T_AedirLinenSlub_M"], unreal.MaterialSamplerType.SAMPLERTYPE_MASKS, slub_uv, 1950)
    age_pre = node(unreal.MaterialExpressionPreSkinnedPosition, -1500, 2200)
    age_at = node(unreal.MaterialExpressionVertexInterpolator, -1300, 2200)
    link(age_pre, age_at, "VS")
    AGE = """
float3 p = Pos / max(BodyScale, 0.01);
float3 c = Base * (1.0 + (Slub.r - 0.5) * 2.0 * SlubContrast);
float uneven = 0.7 + 0.6 * saturate(Slub.g * 0.6 + Macro.b * 0.4);
float band = smoothstep(95.0, 101.0, p.z);
float yellow = max(Yellowing, 0.0) * uneven * (1.0 + 0.35 * band);
c *= pow(YellowTint.rgb, yellow);
float seat = smoothstep(2.0, -7.0, p.y) * exp(-(p.z - 85.0) * (p.z - 85.0) / 70.0);
float thighs = exp(-p.x * p.x / 45.0) * (1.0 - smoothstep(76.0, 90.0, p.z));
float hem = saturate(1.0 - (p.z - 70.0) / 7.0);
float top = smoothstep(99.0, 104.0, p.z);
float reach = 0.75 * seat + 0.8 * thighs + 0.75 * hem + 0.5 * top + 0.1;
float grime = saturate(Grime * reach * smoothstep(0.12, 0.88, Slub.b * 0.65 + Worn.r * 0.35) * 1.5);
return c * lerp(float3(1.0, 1.0, 1.0), GrimeTint.rgb, grime);
"""
    aged = custom(-250, 1800, unreal.CustomMaterialOutputType.CMOT_FLOAT3, AGE, ["Base", "Pos", "Slub", "Macro", "Worn", "SlubContrast", "Yellowing", "YellowTint", "Grime", "GrimeTint", "BodyScale"])
    link(col, aged, "Base")
    link(age_at, aged, "Pos")
    link(slub_m, aged, "Slub", "RGB")
    link(macro_m, aged, "Macro", "RGB")
    link(worn_m, aged, "Worn", "RGB")
    for name, value in (("SlubContrast", 1.0), ("Yellowing", 1.0), ("Grime", 0.6), ("BodyScale", 1.0)):
        link(scalar(name, value), aged, name)
    link(colour("YellowTint", 0.70, 0.58, 0.36), aged, "YellowTint")
    link(colour("GrimeTint", 0.46, 0.38, 0.27), aged, "GrimeTint")
    col = aged
    slubbed = custom(-250, 2100, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "return normalize(float3(Base.xy + SlubN.xy * SlubRelief, Base.z));", ["Base", "SlubN", "SlubRelief"])
    link(nrm, slubbed, "Base")
    link(slub_n, slubbed, "SlubN", "RGB")
    link(scalar("SlubRelief", 1.6), slubbed, "SlubRelief")
    attrs_pin(slubbed, ("Normal",))
    # Coarse thread sewn in big stitches, seams that hold the dirt, deeper creases, and hardly any sheen.
    for name, value in (("WeaveCm", 22.5), ("StitchCm", 1.1), ("StitchWidthCm", 0.17), ("StitchOffsetCm", 0.5), ("SeamShade", 0.38), ("SeamShadeCm", 0.7), ("CreaseRelief", 1.0), ("WornCm", 24.0),
                        ("Roughness", 0.95), ("RoughContrast", 0.5), ("Fuzz", 0.18), ("WeaveContrast", 0.9), ("WeaveOcclusion", 0.7), ("WeaveRelief", 1.2), ("StainAmount", 0.6), ("WearLighten", 1.12)):
        params[name].set_editor_property("default_value", value)
    params["FuzzTint"].set_editor_property("default_value", unreal.LinearColor(0.42, 0.35, 0.22, 1.0))
    params["StitchTint"].set_editor_property("default_value", unreal.LinearColor(0.36, 0.27, 0.14, 1.0))
# The wet and the dirt of the day over all of it (cloth_soil.py).
col, rough, fuzz, cloth = cloth_soil.add_soil(mat, node, custom, link, scalar, colour, col, rough, fuzz, cloth)
# The blood soaked into it and the cuts blades left (cloth_marks.py).
col, rough, whole = cloth_marks.add_marks(mat, node, custom, link, scalar, colour, col, rough)
attrs_pin(col, ("BaseColor",))
attrs_pin(rough, ("Roughness",))
attrs_pin(fuzz, ("SubsurfaceColor",))
attrs_pin(cloth, ("ClearCoat", "CustomData0"))

# The hem's frayed strip: whole near the fold, then a few loose threads (those past FraySparse), each hanging its own length.
FRAY = """
if (Look.a <= 0.001) { return 1.0; }
float id = floor(Seam.y / max(FrayThreadCm, 0.005));
float h = frac(sin(id * 12.9898 + 4.1) * 43758.5453);
float reach = FrayWhole + pow(saturate((h - FraySparse) / max(1.0 - FraySparse, 0.01)), 1.5) * FrayAmount;
float inThread = step(frac(Seam.y / max(FrayThreadCm, 0.005)), FrayThreadFill);
return max(step(Look.a, FrayWhole), inThread * step(Look.a, reach));
"""
fray = custom(-500, 600, unreal.CustomMaterialOutputType.CMOT_FLOAT1, FRAY, ["Look", "Seam", "FrayThreadCm", "FrayAmount", "FrayThreadFill", "FrayWhole", "FraySparse"])
link(look4, fray, "Look")
link(uv1, fray, "Seam")
for name, value in (("FrayThreadCm", 0.07), ("FrayAmount", 0.8), ("FrayThreadFill", 0.35), ("FrayWhole", 0.15), ("FraySparse", 0.6)):
    link(scalar(name, value), fray, name)
# Whole where both the hem's threads and the cuts leave it.
kept = custom(-250, 700, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "return min(A, B);", ["A", "B"])
link(fray, kept, "A")
link(whole, kept, "B")
attrs_pin(kept, ("OpacityMask",))

# The linen drawn a little nearer the eye than it lies, below the band: where a high knee or a long stride swings the thigh
# into the groin the skin under it passes a few millimetres through the cloth, and drawn this way the cloth still hides
# it. Moved straight at the eye, the cloth keeps its outline; the band, where other clothes may lie close over it, stays.
to_eye = node(unreal.MaterialExpressionSubtract, -900, 1500)
link(node(unreal.MaterialExpressionCameraPositionWS, -1100, 1450), to_eye, "A")
link(node(unreal.MaterialExpressionWorldPosition, -1100, 1550, world_position_shader_offset=unreal.WorldPositionIncludedOffsets.WPT_EXCLUDE_ALL_SHADER_OFFSETS), to_eye, "B")
eye_dir = node(unreal.MaterialExpressionNormalize, -700, 1500)
link(to_eye, eye_dir, "VectorInput")
NEARER = "return EyeDir * NearerCm * saturate((NearerTopCm - Pre.z) / max(NearerFadeCm, 0.01));"
nearer = custom(-500, 1500, unreal.CustomMaterialOutputType.CMOT_FLOAT3, NEARER, ["EyeDir", "Pre", "NearerCm", "NearerTopCm", "NearerFadeCm"])
link(eye_dir, nearer, "EyeDir")
link(node(unreal.MaterialExpressionPreSkinnedPosition, -700, 1600), nearer, "Pre")
for name, value in (("NearerCm", 1.0), ("NearerTopCm", 103.0), ("NearerFadeCm", 3.0)):
    link(scalar(name, value), nearer, name)
attrs_pin(nearer, ("WorldPositionOffset",))

lib.recompile_material(mat)
assets.save_loaded_asset(mat)
say("saved %s, %d expressions" % (mat.get_path_name(), lib.get_num_material_expressions(mat)))

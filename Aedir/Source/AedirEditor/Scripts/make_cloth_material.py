# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script="make_cloth_material.py"
# Builds /Game/Aedir/Cloth/M_AedirClothWorn, the material of the catalog's worn garments: the scanned model's own maps
# (BaseColor, Normal, Masks: red roughness, green metal times MetalScale, sampled as M_AedirScanned samples them, so a
# clean dry garment looks as it did there), the Cloth shading model with a fuzz of the cloth's own colour (ClothFuzz, none
# by default, none for metal), two-sided, the wet and the dirt of the day over it (cloth_soil.py), and the blood and the
# cuts of a fight (cloth_marks.py).
import os
import sys
import unreal
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cloth_marks
import cloth_soil

FOLDER = "/Game/Aedir/Cloth"
NAME = "M_AedirClothWorn"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()


def say(text):
    unreal.log_warning("OUT " + text)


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
mat.set_editor_property("used_with_static_lighting", False)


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
        params[name] = node(unreal.MaterialExpressionScalarParameter, -1900, row[0] * 70, parameter_name=name, default_value=value, group="Cloth")
        row[0] += 1
    return params[name]


def colour(name, r, g, b):
    if name not in params:
        params[name] = node(unreal.MaterialExpressionVectorParameter, -1900, row[0] * 70, parameter_name=name, default_value=unreal.LinearColor(r, g, b, 1.0), group="Cloth")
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


mat.set_editor_property("use_material_attributes", True)
attrs = node(unreal.MaterialExpressionMakeMaterialAttributes, 400, 0)
lib.connect_material_property(attrs, "", unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)


def attrs_pin(source, names, out=""):
    for pin_name in names:
        if lib.connect_material_expressions(source, out, attrs, pin_name):
            return
    say("could not link %s to any of %s" % (source.get_name(), names))


# The scanned maps, named as AedirScannedMaterial sets them.
grid = unreal.load_asset("/Engine/EngineMaterials/DefaultWhiteGrid")
base = node(unreal.MaterialExpressionTextureSampleParameter2D, -1300, -900, parameter_name="BaseColor", texture=grid)
normal = node(unreal.MaterialExpressionTextureSampleParameter2D, -1300, -600, parameter_name="Normal",
              texture=unreal.load_asset("/Engine/EngineMaterials/DefaultNormal"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
masks = node(unreal.MaterialExpressionTextureSampleParameter2D, -1300, -300, parameter_name="Masks", texture=grid)
mask_rgb = custom(-1000, -300, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "return M;", ["M"])
link(masks, mask_rgb, "M", "RGB")
attrs_pin(normal, ("Normal",), "RGB")
metal = custom(-700, -200, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "return M.g * MetalScale;", ["M", "MetalScale"])
link(mask_rgb, metal, "M")
link(scalar("MetalScale", 1.0), metal, "MetalScale")
attrs_pin(metal, ("Metallic",))

colour_in = custom(-700, -900, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "return C;", ["C"])
link(base, colour_in, "C", "RGB")
rough_in = custom(-700, -500, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "return M.r;", ["M"])
link(mask_rgb, rough_in, "M")
# The fuzz: the cloth's own colour a little lighter, as loose fibres catch the light.
fuzz_in = custom(-700, -400, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "return saturate(C * FuzzLift);", ["C", "FuzzLift"])
link(base, fuzz_in, "C", "RGB")
link(scalar("FuzzLift", 1.25), fuzz_in, "FuzzLift")
cloth_in = custom(-700, -300, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "return ClothFuzz * (1.0 - M.g);", ["ClothFuzz", "M"])
link(scalar("ClothFuzz", 0.0), cloth_in, "ClothFuzz")
link(mask_rgb, cloth_in, "M")

col, rough, fuzz, cloth = cloth_soil.add_soil(mat, node, custom, link, scalar, colour, colour_in, rough_in, fuzz_in, cloth_in)
# The blood soaked into it and the cuts blades left (cloth_marks.py).
col, rough, whole = cloth_marks.add_marks(mat, node, custom, link, scalar, colour, col, rough)
attrs_pin(whole, ("OpacityMask",))
# A garment worn over another (a shirt over trousers) is drawn LayerOutCm further out from the body below LayerTopCm (on
# the body as made, fading in over LayerFadeCm above it), so the waist and the ties under it do not show through.
layer = custom(-700, 200, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
               "return N * LayerOutCm * saturate((LayerTopCm - Pos.z / max(BodyScale, 0.01)) / max(LayerFadeCm, 0.1));",
               ["N", "Pos", "LayerOutCm", "LayerTopCm", "LayerFadeCm", "BodyScale"])
link(node(unreal.MaterialExpressionVertexNormalWS, -1000, 200), layer, "N")
link(node(unreal.MaterialExpressionPreSkinnedPosition, -1000, 300), layer, "Pos")
link(scalar("LayerOutCm", 0.0), layer, "LayerOutCm")
link(scalar("LayerTopCm", 112.0), layer, "LayerTopCm")
link(scalar("LayerFadeCm", 10.0), layer, "LayerFadeCm")
link(scalar("BodyScale", 1.0), layer, "BodyScale")
attrs_pin(layer, ("WorldPositionOffset",))
attrs_pin(col, ("BaseColor",))
attrs_pin(rough, ("Roughness",))
attrs_pin(fuzz, ("SubsurfaceColor",))
attrs_pin(cloth, ("ClearCoat", "CustomData0"))

lib.recompile_material(mat)
assets.save_loaded_asset(mat)
say("saved %s, %d expressions" % (mat.get_path_name(), lib.get_num_material_expressions(mat)))

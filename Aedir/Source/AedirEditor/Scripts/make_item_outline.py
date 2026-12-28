import unreal

# The outline of the item the player is looking at (M_AedirItemOutline): a thin white edge just outside its silhouette,
# read from the custom stencil the item is drawn into (250 for the item targeted now, 251 for one still fading out),
# hidden where something stands in front of the item. Every amount is a parameter the game drives
# (UAedirItemOutlineComponent).
# It is drawn before the temporal upscaler (after depth of field), at the rendering resolution the stencil has: the
# stencil's silhouette shifts by part of a pixel every frame with the upscaler's jitter, and the upscaler averages those
# frames into a steady, smooth edge. Drawn after it, each frame's hard edge was shown as it fell and the outline shimmered.
# The scene there is linear light scaled by the exposure, so the edge is lit as bright as Brightness times white.
FOLDER = "/Game/Aedir/PostProcess"
NAME = "M_AedirItemOutline"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

CODE = """
float centre = SceneTextureFetchFunc(Parameters, PPI_CustomStencil, float2(0.0, 0.0)).r;
if (abs(centre - 250.0) < 0.5 || abs(centre - 251.0) < 0.5)
{
    return Color;
}
float here = SceneTextureFetchFunc(Parameters, PPI_SceneDepth, float2(0.0, 0.0)).r;
// Rings of samples round the pixel out to the edge's width and half a pixel past it, each ring turned from the last; the
// nearest sample in the item's stencil says how far the silhouette is, and the edge fades over its last pixel.
float reach = max(Width, 0.5) + 0.5;
float a = 0.0;
for (int ring = 1; ring <= 4; ring++)
{
    float r = reach * ring / 4.0;
    for (int i = 0; i < 10; i++)
    {
        float turn = (i + ring * 0.5) * 0.6283185;
        float2 o = float2(cos(turn), sin(turn)) * r;
        float s = SceneTextureFetchFunc(Parameters, PPI_CustomStencil, o).r;
        float w = abs(s - 250.0) < 0.5 ? FadeIn : (abs(s - 251.0) < 0.5 ? FadeOut : 0.0);
        if (w > 0.0)
        {
            float d = SceneTextureFetchFunc(Parameters, PPI_CustomDepth, o).r;
            w = d <= here + Tolerance ? w * saturate(reach - r + 0.5) : 0.0;
        }
        a = max(a, w);
    }
}
return lerp(Color, Tint.rgb * Brightness, saturate(a * Opacity));
"""


def node(mat, kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        unreal.log_warning("OUT could not link %s to %s.%s" % (a.get_name(), b.get_name(), pin))


def scalar(mat, x, y, name, value):
    return node(mat, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


path = FOLDER + "/" + NAME
if assets.does_asset_exist(path):
    assets.delete_asset(path)
mat = tools.create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_POST_PROCESS)
for loc in ("BL_SCENE_COLOR_AFTER_DOF",):
    if hasattr(unreal.BlendableLocation, loc):
        mat.set_editor_property("blendable_location", getattr(unreal.BlendableLocation, loc))
        break
else:
    unreal.log_warning("OUT no blendable location after depth of field")

names = ["Color", "Width", "Opacity", "FadeIn", "FadeOut", "Tolerance", "Tint", "Brightness", "Stencil", "Depth", "Custom"]
code = node(mat, unreal.MaterialExpressionCustom, -300, 0)
pins = []
for n in names:
    pin = unreal.CustomInput()
    pin.set_editor_property("input_name", n)
    pins.append(pin)
code.set_editor_property("inputs", pins)
code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
code.set_editor_property("code", CODE)

colour = node(mat, unreal.MaterialExpressionSceneTexture, -800, -200, scene_texture_id=unreal.SceneTextureId.PPI_POST_PROCESS_INPUT0)
link(colour, code, "Color", "Color")
link(scalar(mat, -800, 0, "Width", 2.0), code, "Width")
link(scalar(mat, -800, 100, "Opacity", 0.5), code, "Opacity")
link(scalar(mat, -800, 200, "FadeIn", 0.0), code, "FadeIn")
link(scalar(mat, -800, 300, "FadeOut", 0.0), code, "FadeOut")
link(scalar(mat, -800, 400, "Tolerance", 40.0), code, "Tolerance")
tint = node(mat, unreal.MaterialExpressionVectorParameter, -800, 500, parameter_name="Tint", default_value=unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
link(tint, code, "Tint")
link(scalar(mat, -800, 600, "Brightness", 1.0), code, "Brightness")
# The scene textures the code reads, named to the material so that they are bound for it.
for i, (tid, pin) in enumerate(((unreal.SceneTextureId.PPI_CUSTOM_STENCIL, "Stencil"), (unreal.SceneTextureId.PPI_SCENE_DEPTH, "Depth"), (unreal.SceneTextureId.PPI_CUSTOM_DEPTH, "Custom"))):
    t = node(mat, unreal.MaterialExpressionSceneTexture, -800, 750 + i * 150, scene_texture_id=tid)
    link(t, code, pin, "Color")

if not lib.connect_material_property(code, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR):
    unreal.log_warning("OUT could not link the outline to the emissive colour")

lib.recompile_material(mat)
assets.save_loaded_asset(mat)
unreal.log_warning("OUT saved %s, %d expressions" % (mat.get_path_name(), lib.get_num_material_expressions(mat)))

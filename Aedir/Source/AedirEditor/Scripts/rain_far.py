# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=rain_far.py
# The far rain (M_AedirRainFar): one cylinder round the eye, just outside the near drops (UAedirPrecipitationSubsystem), drawing
# what lies past them in one pass. For each pixel it walks the view ray out through a few sheets of falling streaks at set
# distances, each hidden where the ground or a wall stands nearer than that sheet, and adds a mist that thickens with the
# depth behind it. The streaks fall at the rain's speed, lean with the wind and stay put in the world as the view turns. Lit by
# the sky light from above and by the sun or moon (its light handed in by the game as Sun), not by lamps and fires near the eye:
# what it draws lies far off.
import unreal

PATH = "/Game/Aedir/Materials"
NAME = "M_AedirRainFar"
lib = unreal.MaterialEditingLibrary
if unreal.EditorAssetLibrary.does_asset_exist(PATH + "/" + NAME):
    mat = unreal.load_asset(PATH + "/" + NAME)
    lib.delete_all_material_expressions(mat)
else:
    mat = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, PATH, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
mat.set_editor_property("two_sided", True)
# Before the depth of field, so hair (put into the picture after this pass) is laid over the far mist. In the later pass the
# mist would be laid over the hair, as thick as what stands behind it, since hair is not in the depth this reads.
mat.set_editor_property("translucency_pass", unreal.MaterialTranslucencyPass.MTP_BEFORE_DOF)

def node(kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e

def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        unreal.log_warning("OUT not linked: %s -> %s.%s" % (a.get_name(), b.get_name(), pin))

CODE = r"""
float3 D = -normalize(CamVec);
float H = max(length(D.xy), 1e-4);
// The ray's length to the nearest thing drawn behind, from the depth along the view.
float Along = max(PixDepth / max(PixDist, 1.0), 1e-3);
float Scene = SceneD / Along;
float Turn = atan2(D.y, D.x);
float2 Side = float2(-D.y, D.x) / H;
float Lean = dot(LeanCm.xy, Side);
float Pixel = max(length(fwidth(D)), 1e-6);
// Straight up or down there are no sheets to look across.
float Level = saturate((H - 0.2) / 0.4);
float Radii[4] = { Sheets.x, Sheets.y, Sheets.z, Sheets.w };
float Gains[4] = { SheetGain.x, SheetGain.y, SheetGain.z, SheetGain.w };
float Clear = 1.0;
[unroll] for (int I = 0; I < 4; I++)
{
    float R = Radii[I];
    float T = R / H;
    float Seen = saturate((Scene - T) / FadeCm) * step(1.0, R);
    float Z = D.z * T;
    float ColumnCm = 6.2831853 * R / Columns;
    float U = Turn / 6.2831853 * Columns - Lean * Z / ColumnCm;
    float Which = fmod(floor(U) + Columns * 64.0, Columns);
    float A = frac(sin(Which * 12.9898 + I * 78.233) * 43758.5453);
    float B = frac(sin(Which * 39.3468 + I * 11.135) * 24634.6345);
    float ColumnPx = 6.2831853 / Columns * H / Pixel;
    float WidePx = StreakCm / ColumnCm * ColumnPx;
    float Drawn = max(WidePx, 1.0);
    float Off = abs(frac(U) - (0.2 + 0.6 * A)) * ColumnPx;
    float Across = saturate(Drawn * 0.5 + 0.5 - Off) * (WidePx / Drawn);
    float V = (CamZ + Z + Now * FallCm * (0.85 + 0.3 * B)) / StreakLenCm + B * 17.0;
    float Cycle = floor(V);
    float Part = frac(V);
    float Here = step(frac(sin(Which * 7.13 + Cycle * 3.71 + I * 1.9) * 9631.17), Density);
    float Length = smoothstep(0.0, 0.15, Part) * (1.0 - smoothstep(Duty * 0.6, Duty, Part));
    Clear *= 1.0 - saturate(Across * Length * Here * Seen * Level * Gains[I] * Streak);
}
float Streaks = 1.0 - Clear;
float Deep = max(min(Scene, MistFarCm) - InnerCm, 0.0);
float Haze = (1.0 - exp(-Deep * MistDensity)) * Mist;
float Opacity = 1.0 - (1.0 - Streaks) * (1.0 - Haze);
float3 Light = Sky * SkyShare + Sun;
float3 Colour = lerp(MistColor, StreakColor, Streaks / max(Streaks + Haze, 1e-4)) * Light;
return float4(Colour, Opacity);
"""

custom = node(unreal.MaterialExpressionCustom, 0, 0, output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT4, description="FarRain", code=CODE)
names = ["CamVec", "SceneD", "PixDepth", "PixDist", "CamZ", "Now", "LeanCm", "Sheets", "SheetGain", "FadeCm", "Columns", "StreakCm",
         "StreakLenCm", "FallCm", "Duty", "Density", "Streak", "Mist", "MistDensity", "MistFarCm", "InnerCm", "StreakColor", "MistColor", "Sky", "SkyShare", "Sun"]
pins = []
for n in names:
    i = unreal.CustomInput()
    i.set_editor_property("input_name", n)
    pins.append(i)
custom.set_editor_property("inputs", pins)

link(node(unreal.MaterialExpressionCameraVectorWS, -900, -400), custom, "CamVec")
link(node(unreal.MaterialExpressionSceneDepth, -900, -320), custom, "SceneD")
link(node(unreal.MaterialExpressionPixelDepth, -900, -240), custom, "PixDepth")
world = node(unreal.MaterialExpressionWorldPosition, -1200, -160)
eye = node(unreal.MaterialExpressionCameraPositionWS, -1200, -80)
away = node(unreal.MaterialExpressionDistance, -900, -160)
link(world, away, "A")
link(eye, away, "B")
link(away, custom, "PixDist")
eye_z = node(unreal.MaterialExpressionComponentMask, -900, -80, r=False, g=False, b=True, a=False)
link(eye, eye_z, "")
link(eye_z, custom, "CamZ")
link(node(unreal.MaterialExpressionTime, -900, 0), custom, "Now")

y = 80
def scalar(name, value):
    global y
    p = node(unreal.MaterialExpressionScalarParameter, -900, y, parameter_name=name, default_value=value)
    y += 80
    link(p, custom, name)

def vector4(name, value):
    global y
    p = node(unreal.MaterialExpressionVectorParameter, -1200, y, parameter_name=name, default_value=value)
    both = node(unreal.MaterialExpressionAppendVector, -900, y)
    link(p, both, "A")
    link(p, both, "B", "A")
    y += 120
    link(both, custom, name)

def vector3(name, value):
    global y
    p = node(unreal.MaterialExpressionVectorParameter, -900, y, parameter_name=name, default_value=value)
    y += 120
    link(p, custom, name)

vector3("LeanCm", unreal.LinearColor(0, 0, 0, 0))
vector4("Sheets", unreal.LinearColor(1200, 2200, 3800, 6500))
vector4("SheetGain", unreal.LinearColor(1, 0.9, 0.8, 0.7))
scalar("FadeCm", 400.0)
scalar("Columns", 900.0)
scalar("StreakCm", 2.0)
scalar("StreakLenCm", 120.0)
scalar("FallCm", 1100.0)
scalar("Duty", 0.3)
scalar("Density", 0.5)
scalar("Streak", 0.0)
scalar("Mist", 0.0)
scalar("MistDensity", 0.0002)
scalar("MistFarCm", 15000.0)
scalar("InnerCm", 800.0)
vector3("StreakColor", unreal.LinearColor(0.7, 0.74, 0.8, 1))
vector3("MistColor", unreal.LinearColor(0.55, 0.58, 0.62, 1))

up = node(unreal.MaterialExpressionConstant3Vector, -1200, y, constant=unreal.LinearColor(0, 0, 1, 1))
sky = node(unreal.MaterialExpressionSkyLightEnvMapSample, -900, y)
link(up, sky, "Direction")
link(node(unreal.MaterialExpressionConstant, -1200, y + 80, r=1.0), sky, "Roughness")
link(sky, custom, "Sky")
y += 160
scalar("SkyShare", 1.0)
vector3("Sun", unreal.LinearColor(0, 0, 0, 1))

colour = node(unreal.MaterialExpressionComponentMask, 300, -60, r=True, g=True, b=True, a=False)
opacity = node(unreal.MaterialExpressionComponentMask, 300, 60, r=False, g=False, b=False, a=True)
link(custom, colour, "")
link(custom, opacity, "")
lib.connect_material_property(colour, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.connect_material_property(opacity, "", unreal.MaterialProperty.MP_OPACITY)
lib.recompile_material(mat)
unreal.EditorAssetLibrary.save_loaded_asset(mat)
unreal.log_warning("OUT [RainFar] built")

# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=limb_cut.py
# M_AedirLimbCut: the flesh of a limb cut across (AedirCutSection makes the face itself, as a real surface).
# - The muscle model's own picture lies on it, never twice alike: it is put together of patches taken from it at random
#   places and turns that run into each other, so no pattern comes back over a big face.
# - A muscle cut across is made of bundles, each its own shade, a thin paler skin between them; the vertex colour's green is
#   the shade of the whole muscle, so the groups of muscles stand apart.
# - The vertex colour's red is 1 at the skin's cut edge, over the fat, to 0 on the muscle, as in M_AedirMuscleCut.
# It makes this one material and touches no other.
import unreal

FOLDER = "/Game/Aedir/Characters/Anatomy"
NAME = "M_AedirLimbCut"
# The square of the muscle's picture with fibres only (its corner and size in the picture's UVs), and how wide on the cut it lies (cm).
PICTURE_AT = (0.296875, 0.421875)
PICTURE_SIZE = 0.0625
PICTURE_CM = 3.0
# The same colours as M_AedirMuscleCut.
DARK = unreal.LinearColor(0.03, 0.002, 0.0015, 1.0)
MID = unreal.LinearColor(0.30, 0.025, 0.018, 1.0)
PALE = unreal.LinearColor(0.28, 0.085, 0.065, 1.0)
BLOOD = unreal.LinearColor(0.075, 0.003, 0.002, 1.0)
GRADE_COLOR = unreal.LinearColor(0.30, 0.006, 0.005, 1.0)
DERMIS = unreal.LinearColor(0.30, 0.12, 0.08, 1.0)
FAT = unreal.LinearColor(0.42, 0.30, 0.11, 1.0)
# The thin skin between the bundles.
SHEATH = unreal.LinearColor(0.34, 0.13, 0.10, 1.0)
# Numbers that can be changed on an instance, with their first values.
NUMBERS = {"MuscleMidAt": 0.3, "MusclePaleCurve": 2.5, "MuscleRemap": 0.9, "BloodGrade": 0.25,
           # How wide a bundle is (cm), how wide the skin between two (cm) and how much it shows, how unlike in shade they are.
           "BundleCm": 0.42, "BundleSkinCm": 0.018, "BundleSkin": 0.45, "BundleApart": 0.3,
           # The shade of the darkest and of the palest muscle.
           "MuscleShadeLeast": 0.5, "MuscleShadeMost": 1.4,
           # Blood in patches: the most of it, and how wide they are (cm).
           "BloodMost": 0.55, "BloodPatchCm": 1.7,
           "FleshRough": 0.42, "BloodRough": 0.16, "FatRough": 0.35, "SkinShare": 0.75}

lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary

CODE = """
struct FCut
{
    float2 Hash(float2 P) { float3 Q = frac(float3(P.xyx) * float3(0.1031, 0.1030, 0.0973)); Q += dot(Q, Q.yzx + 33.33); return frac((Q.xx + Q.yz) * Q.zy); }
    float Soft(float2 P)
    {
        float2 I = floor(P); float2 F = frac(P); F = F * F * (3.0 - 2.0 * F);
        return lerp(lerp(Hash(I).x, Hash(I + float2(1, 0)).x, F.x), lerp(Hash(I + float2(0, 1)).x, Hash(I + float2(1, 1)).x, F.x), F.y);
    }
};
FCut Cut;
float2 P = UV * 10.0 + 500.0;
float Texel = max(length(abs(ddx(UV)) + abs(ddy(UV))) * 10.0, 0.0001);

// The picture, in patches: a net of triangles, each corner with its own place and turn in it; they run into each other.
float2 Net = P / (Cm * 0.5);
float2 Skew = float2(Net.x - Net.y * 0.57735027, Net.y * 1.15470054);
float2 Base = floor(Skew); float2 Part = frac(Skew);
float Up = Part.x + Part.y > 1.0 ? 1.0 : 0.0;
float2 Corners[3] = { Base + Up, Base + float2(1, 0), Base + float2(0, 1) };
float3 Weights = Up > 0.5 ? float3(Part.x + Part.y - 1.0, 1.0 - Part.y, 1.0 - Part.x) : float3(1.0 - Part.x - Part.y, Part.x, Part.y);
Weights = pow(saturate(Weights), 4.0); Weights /= max(Weights.x + Weights.y + Weights.z, 0.0001);
float2 DX = ddx(Net) * 0.5 * Size; float2 DY = ddy(Net) * 0.5 * Size;
float3 Seen = 0.0;
[unroll] for (int K = 0; K < 3; ++K)
{
    float2 Own = Cut.Hash(Corners[K]);
    float S, C; sincos(Own.x * 6.2831853, S, C);
    float2 Middle = float2(Corners[K].x + Corners[K].y * 0.5, Corners[K].y * 0.8660254);
    float2 Off = Net - Middle;
    // A patch never reaches past the square of the picture that has fibres only.
    float2 In = clamp(0.5 + float2(C * Off.x - S * Off.y, S * Off.x + C * Off.y) * 0.5, 0.01, 0.99);
    float2 TX = float2(C * DX.x - S * DX.y, S * DX.x + C * DX.y); float2 TY = float2(C * DY.x - S * DY.y, S * DY.x + C * DY.y);
    Seen += Pic.SampleGrad(PicSampler, At + In * Size, TX, TY).rgb * Weights[K];
}

// Its colours carried over to wet muscle's by their brightness.
float3 Grey = float3(0.2126, 0.7152, 0.0722);
float L = dot(Seen, Grey);
float3 Ramp = L < MidAt ? lerp(Dark, Mid, L / max(MidAt, 0.001)) : lerp(Mid, Pale, pow(saturate((L - MidAt) / max(1.0 - MidAt, 0.001)), max(Curve, 0.01)));
float3 Meat = lerp(Seen, Ramp, saturate(Remap));
float3 Graded = Grade * (dot(Meat, Grey) / max(dot(Grade, Grey), 0.0001));
Meat = lerp(Meat, saturate(Graded), saturate(Strength) * saturate((Meat.r - max(Meat.g, Meat.b)) / max(Meat.r, 0.0001) * 2.0));

// The bundles: cells of uneven size, pushed out of true so their sides are not straight.
float Width = max(BundleCm, 0.05);
float2 Q = P / Width + (float2(Cut.Soft(P / Width * 0.9), Cut.Soft(P / Width * 0.9 + 57.0)) - 0.5) * 0.9;
float2 Cell = floor(Q); float2 Here = frac(Q);
float First = 8.0; float2 FirstTo = 0.0; float2 FirstCell = 0.0;
[unroll] for (int Y = -1; Y <= 1; ++Y) [unroll] for (int X = -1; X <= 1; ++X)
{
    float2 To = float2(X, Y) + Cut.Hash(Cell + float2(X, Y)) - Here;
    float D = dot(To, To);
    if (D < First) { First = D; FirstTo = To; FirstCell = float2(X, Y); }
}
float Side = 8.0;
[unroll] for (int V = -1; V <= 1; ++V) [unroll] for (int U = -1; U <= 1; ++U)
{
    float2 There = FirstCell + float2(U, V);
    float2 To = There + Cut.Hash(Cell + There) - Here;
    float2 Between = To - FirstTo;
    if (dot(Between, Between) > 0.0001) Side = min(Side, dot(0.5 * (To + FirstTo), normalize(Between)));
}
// Too far off to see one, they even out into one shade instead of glittering.
float Clear = saturate(1.5 - Texel / (Width * 0.5));
float Thin = max(SkinCm, 0.001);
float Line = (1.0 - smoothstep(Thin * 0.5, Thin + Texel, max(Side, 0.0) * Width)) * Thin / (Thin + Texel * 0.5) * Clear;
Meat *= 1.0 + BundleApart * (Cut.Hash(Cell + FirstCell + 17.0).y - 0.5) * 2.0 * Clear;
Meat *= lerp(Least, Most, saturate(Shade));
Meat = lerp(Meat, Sheath * lerp(0.6, 1.1, saturate(Shade)), saturate(Line * SkinShows));

// Blood in patches, and lying in the low places between the bundles.
float2 B = P / max(PatchCm, 0.05);
float Patch = Cut.Soft(B) * 0.6 + Cut.Soft(B * 2.7 + 31.0) * 0.28 + Cut.Soft(B * 7.1 + 77.0) * 0.12;
float Wet = smoothstep(0.42, 0.68, Patch);
Meat = lerp(Meat, Blood, BloodMost * Wet);

float Rind = smoothstep(0.12, 0.3, Rim);
return float4(lerp(Meat, Rim > SkinShare ? Dermis : Fat, Rind), lerp(lerp(FleshRough, BloodRough, Wet), FatRough, Rind));
"""


def node(kind, x, y, **props):
    made = lib.create_material_expression(flesh, kind, x, y)
    for key, value in props.items():
        made.set_editor_property(key, value)
    return made


def link(a, b, pin):
    if not lib.connect_material_expressions(a, "", b, pin):
        unreal.log_warning("OUT could not link %s to %s.%s" % (a.get_name(), b.get_name(), pin))


path = FOLDER + "/" + NAME
if assets.does_asset_exist(path):
    # Made again in place: whatever uses it keeps it.
    flesh = unreal.load_asset(path)
    lib.delete_all_material_expressions(flesh)
else:
    flesh = unreal.AssetToolsHelpers.get_asset_tools().create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
flesh.set_editor_property("two_sided", True)

colour = node(unreal.MaterialExpressionVertexColor, -1500, 0)
pins = {
    "UV": node(unreal.MaterialExpressionTextureCoordinate, -1200, -900),
    "Pic": node(unreal.MaterialExpressionTextureObject, -1200, -800, texture=unreal.load_asset(FOLDER + "/T_AnatomyMuscle_A")),
    "At": node(unreal.MaterialExpressionConstant2Vector, -1200, -600, r=PICTURE_AT[0], g=PICTURE_AT[1]),
    "Size": node(unreal.MaterialExpressionConstant, -1200, -500, r=PICTURE_SIZE),
    "Cm": node(unreal.MaterialExpressionScalarParameter, -1200, -400, parameter_name="PictureCm", default_value=PICTURE_CM),
    "Rim": node(unreal.MaterialExpressionComponentMask, -1200, 0, r=True, g=False, b=False, a=False),
    "Shade": node(unreal.MaterialExpressionComponentMask, -1200, 100, r=False, g=True, b=False, a=False),
}
link(colour, pins["Rim"], "")
link(colour, pins["Shade"], "")
for at, (pin, name) in enumerate({"MidAt": "MuscleMidAt", "Curve": "MusclePaleCurve", "Remap": "MuscleRemap", "Strength": "BloodGrade",
                                  "BundleCm": "BundleCm", "SkinCm": "BundleSkinCm", "SkinShows": "BundleSkin", "BundleApart": "BundleApart",
                                  "Least": "MuscleShadeLeast", "Most": "MuscleShadeMost", "BloodMost": "BloodMost", "PatchCm": "BloodPatchCm",
                                  "FleshRough": "FleshRough", "BloodRough": "BloodRough", "FatRough": "FatRough", "SkinShare": "SkinShare"}.items()):
    pins[pin] = node(unreal.MaterialExpressionScalarParameter, -900, -900 + at * 90, parameter_name=name, default_value=NUMBERS[name])
for at, (pin, (name, value)) in enumerate({"Dark": ("MuscleDark", DARK), "Mid": ("MuscleMid", MID), "Pale": ("MusclePale", PALE), "Grade": ("BloodGradeColor", GRADE_COLOR),
                                           "Sheath": ("BundleSkinColor", SHEATH), "Blood": ("BloodColor", BLOOD), "Dermis": ("DermisColor", DERMIS), "Fat": ("FatColor", FAT)}.items()):
    # The colour's three numbers alone.
    whole = node(unreal.MaterialExpressionVectorParameter, -1500, 300 + at * 220, parameter_name=name, default_value=value)
    pins[pin] = node(unreal.MaterialExpressionComponentMask, -1200, 300 + at * 220, r=True, g=True, b=True, a=False)
    link(whole, pins[pin], "")

code = node(unreal.MaterialExpressionCustom, -400, 0)
inputs = []
for name in pins:
    pin = unreal.CustomInput()
    pin.set_editor_property("input_name", name)
    inputs.append(pin)
code.set_editor_property("inputs", inputs)
code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
code.set_editor_property("code", CODE)
for name, made in pins.items():
    link(made, code, name)
seen = node(unreal.MaterialExpressionComponentMask, -150, 0, r=True, g=True, b=True, a=False)
rough = node(unreal.MaterialExpressionComponentMask, -150, 150, r=False, g=False, b=False, a=True)
link(code, seen, "")
link(code, rough, "")
lib.connect_material_property(seen, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(flesh)
assets.save_loaded_asset(flesh)
unreal.log_warning("OUT saved %s" % flesh.get_path_name())

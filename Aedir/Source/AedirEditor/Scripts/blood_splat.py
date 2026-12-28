# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=blood_splat.py   (or through blood_unify.py)
# M_Blood_Splat: a stain where a drop landed, its decal drawn out along the way the drop came with a pointed tail on its far
# end, the flatter it came the longer; fresh and wet as it lands, drying dark and dull from its edge in. The game tells each
# stain in its decal colour when it landed (r), its own number (g), the share of its length that is its body rather than its
# tail (b) and its width over its half length (a); DrySeconds is how long blood takes to dry.
# M_Blood_Pool: a pool, where drops landing on level ground ran together. Its decal colour's r is when its first drop
# landed, g its own number, b when it was last fed. The game tells it its lobes (Lobe0 to Lobe11: where each lies across
# the decal, 0 to 1, and its radius, of the decal's width; none, radius 0), how far they run together where they meet
# (LobeMerge, of the smaller's radius) and how wide its decal is (PoolHalfCm, cm from its middle to its side). It is the
# lobes run together into one, its edge drawn sharp to the pixel; thick fresh blood, almost black-red, glossy so the light
# glints on it while wet; a thin darker rim that dries first (from its first drop on) while its middle stays
# wet as long as blood comes; dried, a dull dark crust.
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
FOLDER = "/Game/Aedir/Materials"
# A pool: its colour fresh and dried (pooled blood is far darker than a thin stain), how much darker its rim is, how wide
# the rim is (cm) and how much sooner than its middle it dries; its roughness and sheen (specular) wet and dried; how much
# its edge wobbles (of the decal's width).
POOL_FRESH = unreal.LinearColor(0.025, 0.0015, 0.0012, 1.0)
POOL_DRIED = unreal.LinearColor(0.018, 0.005, 0.004, 1.0)
POOL_RIM_DARK = 0.55
POOL_RIM_CM = 0.6
POOL_RIM_DRIES_SOONER = 3.0
POOL_ROUGHNESS_WET_DRIED = (0.12, 0.85)
POOL_SPECULAR_WET_DRIED = (0.5, 0.15)
POOL_WOBBLE = 0.006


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


def save(asset):
    assets.save_loaded_asset(asset)
    unreal.log_warning("OUT saved %s" % asset.get_path_name())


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
return float3(Shape, Dry, 1.0);
"""

POOL_CODE = """
// The lobes run together (a smooth union of their circles, as far as LobeMerge of the smaller's radius): how far each place
// lies outside the pool's edge (below 0 inside), across the decal.
float4 L[12] = { L0, L1, L2, L3, L4, L5, L6, L7, L8, L9, L10, L11 };
float D = 1e4;
for (int i = 0; i < 12; ++i)
{
    if (L[i].z > 0.0)
    {
        float d = length(UV - L[i].xy) - L[i].z;
        float k = max(Merge * L[i].z, 1e-4);
        float h = saturate(0.5 + 0.5 * (D - d) / k);
        D = lerp(D, d, h) - k * h * (1.0 - h);
    }
}
float Seed = DC.g * 61.0;
D += @WOBBLE@ * sin(UV.x * 53.0 + Seed) * sin(UV.y * 47.0 + Seed * 1.3);
float Shape = saturate(-D / max(fwidth(D), 1e-4));
// The rim, as wide as RIM_CM on the ground: darker, and drying from the first drop on.
float Rim = saturate(1.0 + D * 2.0 * max(HalfCm, 0.01) / @RIM_CM@);
float DryMid = pow(saturate((Time - DC.b) / max(DrySeconds, 1.0)), 0.6);
float DryRim = pow(saturate((Time - DC.r) * @RIM_SOONER@ / max(DrySeconds, 1.0)), 0.6);
return float3(Shape, lerp(DryMid, max(DryMid, DryRim), Rim), 1.0 - @RIM_DARK@ * Rim);
""".replace("@WOBBLE@", "%.4f" % POOL_WOBBLE).replace("@RIM_CM@", "%.3f" % POOL_RIM_CM).replace("@RIM_SOONER@", "%.3f" % POOL_RIM_DRIES_SOONER).replace("@RIM_DARK@", "%.3f" % POOL_RIM_DARK)


def add_pin(code, name, source, out=""):
    pins = list(code.get_editor_property("inputs"))
    pin = unreal.CustomInput()
    pin.set_editor_property("input_name", name)
    pins.append(pin)
    code.set_editor_property("inputs", pins)
    link(source, code, name, out)


def make_splat(name, pool):
    """The stain material (pool False: M_Blood_Splat) or the pool's (pool True: M_Blood_Pool)."""
    path = FOLDER + "/" + name
    splat = unreal.load_asset(path) if assets.does_asset_exist(path) else unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    lib.delete_all_material_expressions(splat)
    splat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
    splat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
    uv = node(splat, unreal.MaterialExpressionTextureCoordinate, -1200, 0)
    told = node(splat, unreal.MaterialExpressionDecalColor, -1200, 150)
    clock = node(splat, unreal.MaterialExpressionTime, -1200, 300)
    dries = node(splat, unreal.MaterialExpressionScalarParameter, -1200, 400, parameter_name="DrySeconds", default_value=270.0)
    if pool:
        merge = node(splat, unreal.MaterialExpressionScalarParameter, -1200, 500, parameter_name="LobeMerge", default_value=0.5)
        half = node(splat, unreal.MaterialExpressionScalarParameter, -1200, 600, parameter_name="PoolHalfCm", default_value=10.0)
        stain = shape(splat, -900, 200, POOL_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3, UV=uv, Time=clock, DrySeconds=dries, Merge=merge, HalfCm=half)
        for index in range(12):
            lobe = node(splat, unreal.MaterialExpressionVectorParameter, -1500, -400 + index * 120, parameter_name="Lobe%d" % index, default_value=unreal.LinearColor(0.5, 0.5, 0.0, 0.0))
            add_pin(stain, "L%d" % index, lobe, "RGBA")
        fresh, dried_colour = POOL_FRESH, POOL_DRIED
        rough_wet, rough_dried = POOL_ROUGHNESS_WET_DRIED
        spec_wet, spec_dried = POOL_SPECULAR_WET_DRIED
    else:
        way = node(splat, unreal.MaterialExpressionScalarParameter, -1200, 500, parameter_name="TailWay", default_value=1.0)
        stain = shape(splat, -900, 200, STAIN_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3, UV=uv, Time=clock, DrySeconds=dries, Way=way)
        fresh, dried_colour = palette.FRESH, palette.DRIED
        rough_wet, rough_dried = palette.FRESH_ROUGHNESS, palette.DRIED_ROUGHNESS
        spec_wet, spec_dried = palette.SPECULAR, palette.SPECULAR
    add_pin(stain, "DC", told, "RGBA")
    shaped = node(splat, unreal.MaterialExpressionComponentMask, -650, 100, r=True, g=False, b=False, a=False)
    dried = node(splat, unreal.MaterialExpressionComponentMask, -650, 300, r=False, g=True, b=False, a=False)
    darkened = node(splat, unreal.MaterialExpressionComponentMask, -650, -200, r=False, g=False, b=True, a=False)
    link(stain, shaped, "")
    link(stain, dried, "")
    link(stain, darkened, "")
    toned = node(splat, unreal.MaterialExpressionLinearInterpolate, -500, 0)
    link(colour(splat, -650, -100, fresh), toned, "A")
    link(colour(splat, -650, 0, dried_colour), toned, "B")
    link(dried, toned, "Alpha")
    # A pool's rim darker (1 all over a drop's stain).
    tone = node(splat, unreal.MaterialExpressionMultiply, -400, 0)
    link(toned, tone, "A")
    link(darkened, tone, "B")
    dull = node(splat, unreal.MaterialExpressionLinearInterpolate, -400, 200)
    link(number(splat, -650, 400, rough_wet), dull, "A")
    link(number(splat, -650, 500, rough_dried), dull, "B")
    link(dried, dull, "Alpha")
    sheen = node(splat, unreal.MaterialExpressionLinearInterpolate, -400, 350)
    link(number(splat, -650, 550, spec_wet), sheen, "A")
    link(number(splat, -650, 650, spec_dried), sheen, "B")
    link(dried, sheen, "Alpha")
    fade = node(splat, unreal.MaterialExpressionScalarParameter, -650, 750, parameter_name="Fade", default_value=1.0)
    lifetime = node(splat, unreal.MaterialExpressionDecalLifetimeOpacity, -650, 850)
    seen = shape(splat, -400, 500, "return saturate(S * F * Life);", S=shaped, F=fade, Life=lifetime)
    lib.connect_material_property(tone, "", unreal.MaterialProperty.MP_BASE_COLOR)
    lib.connect_material_property(dull, "", unreal.MaterialProperty.MP_ROUGHNESS)
    lib.connect_material_property(sheen, "", unreal.MaterialProperty.MP_SPECULAR)
    lib.connect_material_property(seen, "", unreal.MaterialProperty.MP_OPACITY)
    # No normal of its own: a decal here that writes one draws none of its colour. The ground's own bumps under the wet
    # top glint in the light.

    lib.recompile_material(splat)
    save(splat)


make_splat("M_Blood_Splat", False)
make_splat("M_Blood_Pool", True)

# The wet and the dirt over a worn garment, shared by the clothing materials (make_linen_material.py,
# make_cloth_material.py). It reads the garment's own place on the body as made (its pre-skinned position, which the
# body's reference pose puts at: left +X, front +Y, up +Z, the pelvis at 93.7 cm and the knees at 49.7 cm on a body of
# scale one) and the game's parameters, set from the cloth soil of the creature wearing it (UAedirClothSoilComponent):
# - Wet: how soaked it is, 0 dry to 1 soaked; Soak: how much of that it takes (cloth 1, leather less, metal little);
# - DirtKneeL, DirtKneeR, DirtSeat, DirtHem, DirtFront, DirtBack, DirtLeft, DirtRight: each region 0 clean to 1 caked;
# - MudShare: 0 dry dust to 1 wet mud; HemZ: the garment's lowest edge (cm); BodyScale: the size of the body it was made
#   for against the reference.
# Darkens, smooths (a little gloss) and flattens the fuzz when wet; lays dust or mud in patches over the regions dirtied,
# the more dirt the more of the region covered.
import unreal

# Three noises over the body as made, in 3D so no surface stretches them into bands: r the patches (about 9 cm, with
# finer breaks), g the clumps and grain (about 1 cm), b the wet blotches (about 14 cm). Each 0 to 1, about 0.5 on average.
NOISE = """
struct SoilNoiseF
{
    float Hash(float3 c) { return frac(sin(dot(c, float3(127.1, 311.7, 74.7))) * 43758.5453); }
    float Value(float3 x)
    {
        float3 i = floor(x);
        float3 f = frac(x);
        float3 u = f * f * (3.0 - 2.0 * f);
        float a = lerp(lerp(Hash(i), Hash(i + float3(1, 0, 0)), u.x), lerp(Hash(i + float3(0, 1, 0)), Hash(i + float3(1, 1, 0)), u.x), u.y);
        float b = lerp(lerp(Hash(i + float3(0, 0, 1)), Hash(i + float3(1, 0, 1)), u.x), lerp(Hash(i + float3(0, 1, 1)), Hash(i + float3(1, 1, 1)), u.x), u.y);
        return lerp(a, b, u.z);
    }
};
SoilNoiseF F;
float3 q = Pos / max(BodyScale, 0.01) / max(NoiseCm, 1.0) * 9.0;
float patch = F.Value(q / 9.0) * 0.55 + F.Value(q / 4.5 + 17.0) * 0.3 + F.Value(q / 2.2 + 31.0) * 0.15;
float grain = F.Value(q / 1.2 + 53.0) * 0.6 + F.Value(q / 0.55 + 71.0) * 0.4;
float blot = F.Value(q / 14.0 + 91.0) * 0.6 + F.Value(q / 6.0 + 7.0) * 0.4;
// The patches spread over the whole 0 to 1, so a little dirt shows only their tops.
return float3(saturate((patch - 0.5) * 1.8 + 0.5), grain, blot);
"""

SOIL = """
float s = max(BodyScale, 0.01);
float3 p = Pos / s;
float n = Noise.b;
float wet = saturate(Wet * 1.6 - (1.0 - n) * 0.6 + saturate((p.z - 100.0) / 60.0) * 0.25 * Wet) * Soak;
float legX = p.x > 0.0 ? 11.0 : -11.0;
float2 centre = p.z < 88.0 ? float2(legX, 2.0) : float2(0.0, 2.0);
float2 dir = p.xy - centre;
dir /= max(length(dir), 0.001);
// Each side is dirtied most along the line that met the ground, less round towards its edges.
float front = smoothstep(0.2, 0.95, dir.y);
float back = smoothstep(0.2, 0.95, -dir.y);
float left = smoothstep(0.2, 0.95, dir.x);
float right = smoothstep(0.2, 0.95, -dir.x);
float3 kl = (p - float3(11.8, 6.0, 47.0)) / float3(KneeCm, KneeCm, KneeCm * 1.8);
float3 kr = (p - float3(-11.8, 6.0, 47.0)) / float3(KneeCm, KneeCm, KneeCm * 1.8);
float kneeL = exp(-dot(kl, kl));
float kneeR = exp(-dot(kr, kr));
float seat = smoothstep(0.0, 0.8, -dir.y) * exp(-(p.z - 84.0) * (p.z - 84.0) / 150.0);
float hem = 1.0 - smoothstep(0.0, HemCm, p.z - HemZ / s);
float reach = DirtKneeL * kneeL + DirtKneeR * kneeR + DirtSeat * seat + DirtHem * hem + DirtFront * front + DirtBack * back + DirtLeft * left + DirtRight * right;
// Patches grow out of the contact as the dirt there grows: dust thin and soft-edged, mud thick with lumpy edges.
float edge = lerp(0.12, 0.03, MudShare);
float shape = Noise.r + (Noise.g - 0.5) * lerp(0.12, 0.3, MudShare);
float thr = 1.0 - saturate(reach) * 0.75;
float dirt = smoothstep(thr - edge, thr + edge, shape) * saturate(reach * 3.0);
"""

COLOUR = SOIL + """
float3 grime = lerp(DustTint.rgb, MudTint.rgb, MudShare) * (0.85 + 0.3 * Noise.g);
// Dust lies as a powder the weave shows through; mud covers it.
float cover = lerp(DustOpacity * (0.6 + 0.4 * Noise.g), MudOpacity, MudShare);
float3 c = lerp(Base, grime, dirt * cover);
float lum = dot(c, float3(0.3, 0.59, 0.11));
c = lerp(float3(lum, lum, lum), c, 1.0 + WetSaturate * wet) * lerp(1.0, WetDarken, wet);
if (DebugSoil > 0.5) { c = float3(dirt, reach * 0.5, wet); }
return max(c, 0.0);
"""

ROUGH = SOIL + """
float r = lerp(Base, lerp(DustRoughness, MudRoughness, MudShare), dirt);
return saturate(lerp(r, WetRoughness, wet));
"""

FUZZ = SOIL + """
return Base * (1.0 - WetFuzzLoss * wet) * (1.0 - 0.5 * dirt) * lerp(1.0, WetDarken, wet);
"""

CLOTH = SOIL + """
return saturate(Base * (1.0 - WetFuzzLoss * wet));
"""

REGIONS = ["DirtKneeL", "DirtKneeR", "DirtSeat", "DirtHem", "DirtFront", "DirtBack", "DirtLeft", "DirtRight"]
PINS = REGIONS + ["Pos", "Noise", "Wet", "Soak", "MudShare", "HemZ", "HemCm", "BodyScale", "KneeCm"]


def empty(mat):
    """Removes every node of an existing material: delete_all leaves some behind, so what is left goes one by one."""
    lib = unreal.MaterialEditingLibrary
    lib.delete_all_material_expressions(mat)
    for left in lib.get_material_expressions(mat):
        lib.delete_material_expression(mat, left)


def add_soil(mat, node, custom, link, scalar, colour, colour_in, rough_in, fuzz_in, cloth_in, x=-150, y=-900):
    """Puts the soil between the garment's own colour, roughness, fuzz colour and cloth amount and the material's
    attributes; returns the four new outputs in that order."""
    lib = unreal.MaterialEditingLibrary
    pre = node(unreal.MaterialExpressionPreSkinnedPosition, x - 900, y - 300)
    # The position as made is known to the vertices only: passed on to each pixel.
    carry = node(unreal.MaterialExpressionVertexInterpolator, x - 700, y - 300)
    link(pre, carry, "VS")
    noise = custom(x - 500, y - 200, unreal.CustomMaterialOutputType.CMOT_FLOAT3, NOISE, ["Pos", "BodyScale", "NoiseCm"])
    link(carry, noise, "Pos")
    link(scalar("BodyScale", 1.0), noise, "BodyScale")
    link(scalar("SoilNoiseCm", 9.0), noise, "NoiseCm")

    def soil(code, out_type, base, extra, yy):
        c = custom(x, yy, out_type, code, ["Base"] + PINS + extra)
        link(base, c, "Base")
        link(carry, c, "Pos")
        link(noise, c, "Noise")
        link(scalar("Wet", 0.0), c, "Wet")
        link(scalar("Soak", 1.0), c, "Soak")
        for name in REGIONS:
            link(scalar(name, 0.0), c, name)
        link(scalar("MudShare", 0.0), c, "MudShare")
        link(scalar("HemZ", 0.0), c, "HemZ")
        link(scalar("HemCm", 9.0), c, "HemCm")
        link(scalar("BodyScale", 1.0), c, "BodyScale")
        link(scalar("KneeCm", 8.0), c, "KneeCm")
        for name in extra:
            if name in ("DustTint", "MudTint"):
                link(colour(name, *((0.24, 0.20, 0.15) if name == "DustTint" else (0.09, 0.065, 0.045))), c, name)
            else:
                link(scalar(name, {"DustOpacity": 0.55, "MudOpacity": 0.9, "WetSaturate": 0.25, "WetDarken": 0.55, "DebugSoil": 0.0, "DustRoughness": 0.95,
                                   "MudRoughness": 0.62, "WetRoughness": 0.8, "WetFuzzLoss": 0.75}[name]), c, name)
        return c

    col = soil(COLOUR, unreal.CustomMaterialOutputType.CMOT_FLOAT3, colour_in, ["DustTint", "MudTint", "DustOpacity", "MudOpacity", "WetSaturate", "WetDarken", "DebugSoil"], y)
    rough = soil(ROUGH, unreal.CustomMaterialOutputType.CMOT_FLOAT1, rough_in, ["DustRoughness", "MudRoughness", "WetRoughness"], y + 250)
    fuzz = soil(FUZZ, unreal.CustomMaterialOutputType.CMOT_FLOAT3, fuzz_in, ["WetFuzzLoss", "WetDarken"], y + 500)
    cloth = soil(CLOTH, unreal.CustomMaterialOutputType.CMOT_FLOAT1, cloth_in, ["WetFuzzLoss"], y + 750)
    return col, rough, fuzz, cloth

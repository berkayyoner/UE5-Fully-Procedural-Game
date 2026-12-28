# The marks a fight leaves on clothes, shared by the clothing materials (M_AedirClothWorn, M_AedirLinen): blood soaked
# into the cloth and the slits and holes blades left in it. The game writes them into the Marks texture (AedirClothCut.cpp),
# one column each, in the bind pose of the body that wears the garment, the frame PreSkinnedPosition gives:
#   row 0: a stain's middle and radius; row 1: how much blood, how dry (0 fresh, 1 dry), how far it crept down, its seed;
#   row 2: a cut's middle and half length (below 0 for the round hole of a point, its radius);
#   row 3: the way it runs along the cloth and half how far it gapes; row 4: the way out of the body there and its seed.
# A cut is open where the blade went through, tapering to its two ends, its edges torn into strands of fibre of uneven
# length and lighter than the weave, a few loose threads left across it, its rim darker and wet with the blood of the
# wound under it.
import unreal

MARKS = """
float4 R = float4(0.0, 0.0, 1.0, 0.0);
float DrySum = 0.0;
float BloodSum = 0.0;
[loop] for (int i = 0; i < (int)StainCount; i++)
{
    float4 A = Marks.Load(int3(i, 0, 0));
    float4 B = Marks.Load(int3(i, 1, 0));
    float3 Q = Pos - A.xyz;
    // It creeps down the cloth as made, as far as it ran.
    Q.z = Q.z < 0.0 ? min(0.0, Q.z + B.z) : Q.z;
    float Reach = A.w * 1.3 + StainEdgeCm;
    float D2 = dot(Q, Q);
    if (D2 > Reach * Reach) continue;
    float Wob = 0.5 * sin(dot(Pos, float3(0.9, 1.3, 0.7)) + B.w) + 0.3 * sin(dot(Pos, float3(2.3, -1.7, 2.9)) + B.w * 2.0);
    float S = saturate((A.w * (1.0 + StainWobble * Wob) - sqrt(D2)) / max(StainEdgeCm, 0.1)) * B.x;
    R.y = max(R.y, S);
    DrySum += S * B.y;
    BloodSum += S;
}
R.z = BloodSum > 0.0 ? DrySum / BloodSum : 1.0;
[loop] for (int j = 0; j < (int)CutCount; j++)
{
    float4 C = Marks.Load(int3(j, 2, 0));
    float4 D = Marks.Load(int3(j, 3, 0));
    float4 E = Marks.Load(int3(j, 4, 0));
    float3 Q = Pos - C.xyz;
    // Only the cloth over the wound, on the side of the body it is on (not the garment's far side or a sleeve behind).
    float Out = dot(Q, E.xyz);
    if (Out < -OutBackCm || Out > OutCm) continue;
    if (dot(Nrm, E.xyz) < FacingMin) continue;
    float L = abs(C.w);
    float a = dot(Q, D.xyz);
    float w = dot(Q, cross(E.xyz, D.xyz));
    // Off: how far outside the opening's clean line (below 0 inside it); u: the way along its edge, in cm.
    float Off;
    float u;
    if (C.w < 0.0)
    {
        // A point's hole: round, torn further at a few places.
        float Turn = atan2(w, a);
        u = Turn * L;
        Off = length(float2(a, w)) - L * (0.85 + 0.3 * (0.5 + 0.5 * sin(Turn * 3.0 + E.w * 5.1) * sin(Turn * 2.0 + E.w)));
    }
    else
    {
        // A slit: open along the blade's way, gaping most in its middle and closing to a point at each end, its middle
        // line wandering a little.
        float t = a / max(L, 0.1);
        w += D.w * 0.3 * sin(a * 0.8 + E.w);
        Off = max(abs(w) - D.w * sqrt(saturate(1.0 - t * t)), abs(a) - L);
        u = a;
    }
    if (Off > RimCm + FrayCm) continue;
    // The torn edge, worked out for each point of the cloth from the cut itself, so it stays sharp however near it is
    // seen: the line where the weave broke wavers smoothly, and out of it into the opening stand the torn yarns (each
    // its own length, slanting a little, tapering to a point) with finer loose fibres between them.
    float Waver = EdgeWaverCm * (0.5 * sin(u * 2.1 + E.w) + 0.3 * sin(u * 5.3 + E.w * 2.0) + 0.2 * sin(u * 11.7 + E.w * 3.0));
    float In = -(Off - FrayCm * 0.5 + Waver);
    float Yu = (u + StrandSlant * In) * StrandsPerCm;
    float YId = floor(Yu);
    float YLen = FrayCm * frac(sin(YId * 12.9898 + E.w * 7.13) * 43758.5453);
    float Yarn = YLen * pow(saturate(1.0 - abs(2.0 * frac(Yu) - 1.0)), TipSharp);
    float Fu = (u - StrandSlant * In) * FineStrandsPerCm;
    float FId = floor(Fu);
    float FLen = FineFrayCm * frac(sin(FId * 39.3468 + E.w * 1.77) * 43758.5453);
    float Fibre = FLen * pow(saturate(1.0 - abs(2.0 * frac(Fu) - 1.0)), TipSharp * 2.0);
    float Strand = saturate(YLen / max(FrayCm, 0.01));
    bool Open = In > max(Yarn, Fibre);
    // A loose thread left straight across a slit here and there, as thin as a fine fibre.
    float Tu = a * StrandsPerCm;
    float Loose = frac(sin(floor(Tu) * 78.233 + E.w * 3.71) * 43758.5453);
    if (Open && C.w > 0.0 && Loose < ThreadShare && abs(frac(Tu) - 0.5) < 0.5 * StrandsPerCm / FineStrandsPerCm * 0.4 && abs(a) < L * 0.8) Open = false;
    if (Open) R.x = 1.0;
    // The torn yarns and fibres standing in the opening: lighter than the woven cloth (told by x of 0.25).
    else if (In > 0.0) R.x = max(R.x, 0.25);
    // The rim: soaked and darkened in a soft band round the opening, less on the strands.
    float Rim = Off > 0.0 ? saturate(1.0 - Off / max(RimCm, 0.05)) : 0.35;
    R.w = max(R.w, Open ? 0.0 : Rim * (0.7 + 0.3 * Strand));
}
return R;
"""

# The cloth's colour with the blood in it: wet blood a deep red, dried a dark brown, darker on dark cloth than on light,
# and the torn rim darker.
COLOUR = """
float3 Blood = lerp(BloodWet, BloodDry, M.z) * saturate(dot(Base, float3(0.3, 0.59, 0.11)) * 3.0 + 0.2);
float Soak = saturate(max(M.y, M.w * CutRimBlood));
float Fibre = M.x > 0.1 && M.x < 0.5 ? 1.0 : 0.0;
return lerp(Base, Blood, Soak * BloodCover) * (1.0 - CutRimDark * M.w * (1.0 - Fibre)) * (1.0 + FibreLift * Fibre);
"""

ROUGH = """
float Soak = saturate(max(M.y, M.w * CutRimBlood));
return lerp(Base, lerp(BloodWetRoughness, Base, M.z), Soak);
"""


def add_marks(mat, node, custom, link, scalar, colour, col, rough, x=-150, y=900):
    """Puts the blood and the cuts over the cloth's colour and roughness; returns the new colour, roughness and the
    opacity mask (1 where the cloth is whole)."""
    pre = node(unreal.MaterialExpressionPreSkinnedPosition, x - 900, y)
    carry = node(unreal.MaterialExpressionVertexInterpolator, x - 700, y)
    link(pre, carry, "VS")
    pre_n = node(unreal.MaterialExpressionPreSkinnedNormal, x - 900, y + 100)
    carry_n = node(unreal.MaterialExpressionVertexInterpolator, x - 700, y + 100)
    link(pre_n, carry_n, "VS")
    data = node(unreal.MaterialExpressionTextureObjectParameter, x - 700, y + 200, parameter_name="Marks",
                texture=unreal.load_asset("/Engine/EngineResources/Black"), group="Marks")
    pins = ["Pos", "Nrm", "Marks", "StainCount", "CutCount", "StainEdgeCm", "StainWobble", "OutCm", "OutBackCm", "FacingMin",
            "FrayCm", "RimCm", "StrandsPerCm", "ThreadShare", "EdgeWaverCm", "StrandSlant", "TipSharp", "FineStrandsPerCm", "FineFrayCm"]
    marks = custom(x - 400, y, unreal.CustomMaterialOutputType.CMOT_FLOAT4, MARKS, pins)
    link(carry, marks, "Pos")
    link(carry_n, marks, "Nrm")
    link(data, marks, "Marks")
    for name, value in (("StainCount", 0.0), ("CutCount", 0.0), ("StainEdgeCm", 2.5), ("StainWobble", 0.3), ("OutCm", 12.0),
                        ("OutBackCm", 3.0), ("FacingMin", -0.2), ("FrayCm", 0.35), ("RimCm", 0.8), ("StrandsPerCm", 6.0), ("ThreadShare", 0.07),
                        ("EdgeWaverCm", 0.12), ("StrandSlant", 0.5), ("TipSharp", 1.5), ("FineStrandsPerCm", 22.0), ("FineFrayCm", 0.18)):
        link(scalar(name, value), marks, name)
    col_out = custom(x, y - 150, unreal.CustomMaterialOutputType.CMOT_FLOAT3, COLOUR,
                     ["Base", "M", "BloodWet", "BloodDry", "BloodCover", "CutRimBlood", "CutRimDark", "FibreLift"])
    link(col, col_out, "Base")
    link(marks, col_out, "M")
    link(colour("BloodWet", 0.16, 0.008, 0.006), col_out, "BloodWet")
    link(colour("BloodDry", 0.06, 0.018, 0.012), col_out, "BloodDry")
    for name, value in (("BloodCover", 0.9), ("CutRimBlood", 0.5), ("CutRimDark", 0.2), ("FibreLift", 1.2)):
        link(scalar(name, value), col_out, name)
    rough_out = custom(x, y + 150, unreal.CustomMaterialOutputType.CMOT_FLOAT1, ROUGH, ["Base", "M", "CutRimBlood", "BloodWetRoughness"])
    link(rough, rough_out, "Base")
    link(marks, rough_out, "M")
    link(scalar("CutRimBlood", 0.5), rough_out, "CutRimBlood")
    link(scalar("BloodWetRoughness", 0.35), rough_out, "BloodWetRoughness")
    # For measuring (aedir.ClothCutView 1): the cloth stays whole and the openings are drawn green instead.
    shown = custom(x + 250, y - 150, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "return lerp(C, float3(0.0, 1.0, 0.0), step(0.5, M.x) * CutDebug);", ["C", "M", "CutDebug"])
    link(col_out, shown, "C")
    link(marks, shown, "M")
    link(scalar("CutDebug", 0.0), shown, "CutDebug")
    whole = custom(x, y + 300, unreal.CustomMaterialOutputType.CMOT_FLOAT1, "return 1.0 - step(0.5, M.x) * (1.0 - CutDebug);", ["M", "CutDebug"])
    link(marks, whole, "M")
    link(scalar("CutDebug", 0.0), whole, "CutDebug")
    return shown, rough_out, whole

# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=anatomy.py
# The body's three layers: what a cut does to the skin, and the muscle and bone under it.
# - The game gives every open cut to the materials in a small data texture (Cuts, UAedirWoundComponent): three rows, a texel
#   for each cut: its middle in the bind pose and half its length; the way it runs and half its width; the way off the skin
#   and, in w, how deep it goes and how the muscle gapes: its whole part the depth in hundredths (0: only the skin is cut;
#   1 to 99: cut into the muscle, short of the bone; 100: through the muscle to the bone), its fraction the share of the
#   skin's half width the muscle gapes.
# - M_AedirSkinOpen is the MetaHuman skin with those cuts opened: gone inside a cut, raw red round its lips. The body's and
#   the face's skins have a copy each on it (<name>_Open), worn only while there is a cut to show. The body's is drawn from
#   inside too, dark: the last thing behind a cut where the muscle has a gap. A cut is ragged, of uneven width and torn on
#   past its ends, its lips raw and the skin round it bruised and grazed.
# - M_AedirMuscle is the muscle under it, drawn only round the cuts, soaked in blood, dark under the lips. A deep cut opens
#   it as well, and the bone shows; one short of the bone cuts a dark groove into it, and the bone stays hidden. Behind a cut lies the dark inside of the muscle on the body's far side.
# - M_AedirMuscleCut is the flesh of a limb cut across: bundles of muscle with the pale skin between them, under blood.
# - M_AedirBoneCut is a bone's cut end: dense bone round a spongy middle, bloody.
# - M_AedirBone (an instance a bone, MI_AedirBone_<slot>) is the bones, stained with blood; on the body (Masked 1) drawn only
#   where a deep cut is open to them, so they never show through whole skin.
# - The blood on the skin (M_AedirBloodSkin) is thick and dark, thin over an open cut and its lips, so the muscle shows.
# On a piece cut off the bind pose (place and facing) is in the second to fourth UV instead, round the point PieceAt, with
# OnPiece 1.
import os
import sys
import unreal

try:
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
except NameError:
    sys.path.insert(0, os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Source", "AedirEditor", "Scripts"))
import blood_palette

FOLDER = "/Game/Aedir/Characters/Anatomy"
SKINS = ["/Game/Aedir/Characters/MetaHuman/Build/MHC_AedirMan/Body/Materials/MI_Body_Baked_VT",
         "/Game/Aedir/Characters/MetaHuman/Build/MHC_AedirMan/Face/Materials/MI_Face_Skin_Baked_LOD3_VT"]
# The shape of a cut as a blow leaves it, not a clean lens: how much its width swells and narrows along it (a share of its
# half width, up and down), how far its middle line wanders from side to side (a share of its half width), how ragged its
# edge is at a coarse and a fine size (shares of its half width) and at the finest (cm), how unevenly long its two ends are
# (a share of its half length), and the thin tear the skin carries on past each end (as a share of its half length, and
# its width as a share of the half width).
CUT_WIDTH_VARY = 0.45
CUT_MEANDER = 0.35
CUT_RAGGED = 0.4
CUT_RAGGED_FINE = 0.14
CUT_RAGGED_CM = 0.012
CUT_END_SKEW = 0.3
# A split crushed open by blunt blows (its half length told as below 0): no long clean line but a torn, roughly round hole,
# its rim notched at SPLIT_RAGGED of its radius and torn out in SPLIT_TEARS short splits (a share, up to 1, of its radius
# long), each SPLIT_TEAR_SHARP sharp; under it the flesh is torn to SPLIT_GROOVE_SHARE of its width.
SPLIT_RAGGED = 0.5
SPLIT_TEARS = 3.0
SPLIT_TEAR_LONG = 1.2
SPLIT_TEAR_SHARP = 7.0
SPLIT_GROOVE_SHARE = 0.6
CUT_TAIL_SHARE = 0.35
CUT_TAIL_WIDE = 0.15
# The raw lips of a cut: their colour, how wide they are (cm, from the least to the most along the edge) and how far they
# cover the skin at the edge.
LIP = unreal.LinearColor(0.12, 0.006, 0.005, 1.0)
LIP_MIN_CM = 0.2
LIP_MAX_CM = 0.45
LIP_MOST = 1.0
# The lips are thick flesh, swollen: raw dark red at the edge, a swollen pink-red further out; the skin rises this high (cm)
# at their crest, this far out from the edge (cm), and falls away this deep (cm) into the opening, shading them round.
LIP_SWOLLEN = unreal.LinearColor(0.26, 0.05, 0.04, 1.0)
LIP_SWELL_CM = 0.2
LIP_CREST_CM = 0.3
LIP_DROP_CM = 0.3
# The skin round a cut, bruised and scraped by the blow: a dark purple red here, a raw grazed pink there, over this far
# from the edge (cm) and at most this much.
RIM_BRUISE = unreal.LinearColor(0.05, 0.009, 0.016, 1.0)
RIM_GRAZE = unreal.LinearColor(0.13, 0.022, 0.017, 1.0)
RIM_CM = 1.4
RIM_MOST = 0.6
# The inside of the skin, seen through a cut where no muscle lies behind it.
SKIN_INSIDE = unreal.LinearColor(0.16, 0.03, 0.024, 1.0)
# The muscle: how bright against its picture, how much blood lies on it (from the least to the most, in patches), and how
# far round a cut it is drawn (cm).
MUSCLE_TINT = unreal.LinearColor(0.40, 0.20, 0.18, 1.0)
MUSCLE_BLOOD = unreal.LinearColor(0.075, 0.003, 0.002, 1.0)
MUSCLE_CLOT = unreal.LinearColor(0.025, 0.002, 0.0015, 1.0)
MUSCLE_BLOOD_MIN = 0.3
MUSCLE_BLOOD_MAX = 0.65
MUSCLE_ROUND_CM = 3.0
# The inside of the muscle on the body's far side is drawn only behind a cut: this far out from it across the skin (cm,
# beyond its half length) and this deep under it. Drawn everywhere, it showed wherever the muscle came out through the skin.
MUSCLE_BACK_REACH_CM = 4.0
MUSCLE_BACK_DEEP_CM = 30.0
# The muscle's own lips round a deep cut: how wide they are (cm), how much blood lies on them and how bright they are. And how
# bright the inside of the muscle is, seen through the cut.
MUSCLE_LIP_CM = 0.3
MUSCLE_LIP_BLOOD = 0.75
MUSCLE_LIP_SHADE = 0.55
MUSCLE_INSIDE_SHADE = 0.8
# The muscle's inside, seen through a deep cut, is the flesh cut through: raw meat this much soaked in blood. It lies under
# the skin and in the body's shadow, lit by little but what comes in through the opening; it is given that light of its own,
# as bright as the game says the cut's light is (CutLight, by the hour, see the wound component).
MUSCLE_INSIDE_BLOOD = 0.45
MUSCLE_ABOVE_SKIN_CM = 0.5
# The muscle's picture has its tendons and sheaths white: inside a cut, soaked and in shadow, they would show as pale
# slivers on every face of the muscles there. Inside, its colour is taken from its red alone (no brighter than
# MUSCLE_INSIDE_RED_MOST), in the muscle's own hue.
MUSCLE_INSIDE_HUE = (1.0, 0.12, 0.09)
MUSCLE_INSIDE_RED_MOST = 0.28
# The muscle is many muscles, each its own shell: under a deep cut the outsides of the deeper ones show too, pale and lit as
# if on the surface. Inside the cut's outline (fading in over MUSCLE_INNER_FADE_CM), or deeper under it than
# MUSCLE_INNER_FROM_CM, they are drawn as the flesh inside is.
MUSCLE_INNER_FROM_CM = 1.0
MUSCLE_INNER_FADE_CM = 0.8
# How much of the sun's light the flesh inside a cut takes (of its colour); the rest it has from CutLight.
MUSCLE_INNER_SUNLIT = 0.3
# The sky does not reach into a deep cut, but the engine lets it shine off the wet flesh there as off open skin: in pale
# slivers along every face of the muscles inside. Inside it is this rough and reflects this little.
MUSCLE_INNER_ROUGH = 0.5
MUSCLE_INNER_SPECULAR = 0.08
# How wet the muscle is (roughness, dry to soaked).
# A cut into the muscle short of the bone: a groove in it, at the shallowest this share of the length and of the width of an
# opening to the bone (growing to all of them as it goes deeper); dark and wet in it, darkest (this bright) down its middle,
# over this far from its edge (cm).
GROOVE_LONG = 0.55
GROOVE_WIDE = 0.45
GROOVE_DARKEST = 0.12
GROOVE_FALL_CM = 0.35
MUSCLE_ROUGH_DRY = 0.45
MUSCLE_ROUGH_WET = 0.12
# The bones under the body: drawn only where a cut is open to them, this far round its opening in the muscle (cm) and this
# deep under the skin (cm). Elsewhere the skin hides them, even where they come out through it as a limb folds.
BONE_ROUND_CM = 1.5
BONE_DEEP_CM = 14.0
# The blood on a bone: how pale the bone is under it, the blood's colour, and how much of it lies on the bone (least to most,
# in patches); at the bottom of a fresh cut most of the bone is under blood.
BONE_TINT = unreal.LinearColor(0.75, 0.55, 0.48, 1.0)
BONE_BLOOD = unreal.LinearColor(0.07, 0.004, 0.003, 1.0)
BONE_BLOOD_MIN = 0.4
BONE_BLOOD_MAX = 0.8
# The blood on the skin: thick enough to hide it. Its colour fresh and dried, its sheen, how thick it lies however light the
# wound (the least share of full) and down its runs, how much of it is left inside an open cut, how far in from the edge
# (cm) it brims full over the lips and fills the cut before it thins over this far (cm), and how far off the skin it is
# drawn (cm): laid exactly on it, it took the skin's own shadow in fine stripes, and looked thin. Round a cut it wells out
# all along it, as far from it as this share of its blood's radius, and its runs start from all along its lips.
BLOOD_FRESH = blood_palette.FRESH
BLOOD_DRIED = blood_palette.DRIED
BLOOD_FRESH_ROUGHNESS = blood_palette.FRESH_ROUGHNESS
BLOOD_SPECULAR = blood_palette.SPECULAR
BLOOD_DRIED_ROUGHNESS = blood_palette.DRIED_ROUGHNESS
BLOOD_OPACITY = 1.0
BLOOD_LEAST_SHARE = 1.0
BLOOD_RUN_SHARE = 1.0
BLOOD_OVER_CUT = 0.05
BLOOD_FILL_CM = 0.05
BLOOD_THIN_CM = 0.35
BLOOD_BRIM_SHARE = 0.55
# Runs down from a cut's lower lip, each leaving from its own point along the cut: this many per way the blood ran, more
# for a longer cut (one more per BLOOD_RUNS_PER_CM of its half length), at most BLOOD_RUNS_MAX.
BLOOD_RUNS_MIN = 1
BLOOD_RUNS_MAX = 3
BLOOD_RUNS_PER_CM = 0.25
# The first run is the main one, as long as the blood has run and BLOOD_RUN_MAIN_CM half wide; the others are shorter
# (a share of it from Min to Max) and thinner (BLOOD_RUN_THIN_CM half wide, Min to Max).
BLOOD_RUN_MAIN_CM = 0.32
BLOOD_RUN_THIN_CM_MIN = 0.13
BLOOD_RUN_THIN_CM_MAX = 0.2
BLOOD_RUN_LENGTH_MIN = 0.3
BLOOD_RUN_LENGTH_MAX = 0.75
# Wider where it leaves the lip (BLOOD_RUN_LIP_WIDE times more, fading over BLOOD_RUN_LIP_CM), narrowing to its tip
# (BLOOD_RUN_TIP_SHARE of its width at the end), wandering BLOOD_RUN_WANDER_CM side to side as it runs.
BLOOD_RUN_LIP_WIDE = 1.2
BLOOD_RUN_LIP_CM = 0.8
BLOOD_RUN_TIP_SHARE = 0.55
BLOOD_RUN_WANDER_CM = 0.04
# However long the blood has run, a run goes no further than this from the cut (it is spread thin and dries on the way).
BLOOD_RUN_LONGEST_CM = 16.0
BLOOD_LIFT_CM = 0.15
# Cross-sections of a severed limb: how much of the cut flesh is under blood (least and most, in patches).
FLESH_BLOOD_MIN = 0.3
FLESH_BLOOD_MAX = 0.7
# The rim of a limb's cut face: the skin cut through (its outer share of the rim) and the fat under it, their colours, how
# bloody the fat is, how rough it and the flesh are, and how far the bundles of muscle stand up between their seams (cm).
CUT_SKIN_SHARE = 0.75
CUT_DERMIS = unreal.LinearColor(0.30, 0.12, 0.08, 1.0)
CUT_FAT = unreal.LinearColor(0.42, 0.30, 0.11, 1.0)
CUT_FAT_BLOOD = 0.6
CUT_FAT_ROUGH = 0.35
CUT_BULGE_CM = 0.12
CUT_FLESH_ROUGH = 0.3
# A bone's cut end: the bone, the blood and marrow in it, and how much blood is on it at least.
BONE_END = unreal.LinearColor(0.42, 0.26, 0.18, 1.0)
BONE_END_BLOOD = unreal.LinearColor(0.10, 0.006, 0.004, 1.0)
BONE_END_BLOOD_LEAST = 0.15

lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

# How far inside the nearest cut a point is, in cm (below 0 outside, how far off it); the wobble of its edge; and how far
# inside the nearest opening in the muscle down to the bone, and inside the nearest groove cut into the muscle short of
# the bone. The third row's w is how deep the cut goes (its whole part, in hundredths: 0 the skin alone, 100 to the bone)
# and how wide the muscle gapes as a share of the skin's half width (its fraction). A cut is as a blade leaves it: wider here and narrower there, its middle line
# wandering, its two ends of unequal length and each carried on by a thin tear, its edge ragged at three sizes.
CUT_CODE = """
float Best = -100.0;
float Deep = -100.0;
float Groove = -100.0;
float3 C = P * 2.3; float3 F = frac(C); float3 I = floor(C); F = F * F * (3.0 - 2.0 * F);
float4 Ka = frac(sin(float4(dot(I, float3(127.1, 311.7, 74.7)), dot(I + float3(1,0,0), float3(127.1, 311.7, 74.7)), dot(I + float3(0,1,0), float3(127.1, 311.7, 74.7)), dot(I + float3(1,1,0), float3(127.1, 311.7, 74.7)))) * 43758.5453);
float4 Kb = frac(sin(float4(dot(I + float3(0,0,1), float3(127.1, 311.7, 74.7)), dot(I + float3(1,0,1), float3(127.1, 311.7, 74.7)), dot(I + float3(0,1,1), float3(127.1, 311.7, 74.7)), dot(I + float3(1,1,1), float3(127.1, 311.7, 74.7)))) * 43758.5453);
float Noise = lerp(lerp(lerp(Ka.x, Ka.y, F.x), lerp(Ka.z, Ka.w, F.x), F.y), lerp(lerp(Kb.x, Kb.y, F.x), lerp(Kb.z, Kb.w, F.x), F.y), F.z);
float3 C2 = P * 7.1 + 3.7; float3 F2 = frac(C2); float3 I2 = floor(C2); F2 = F2 * F2 * (3.0 - 2.0 * F2);
float4 La = frac(sin(float4(dot(I2, float3(127.1, 311.7, 74.7)), dot(I2 + float3(1,0,0), float3(127.1, 311.7, 74.7)), dot(I2 + float3(0,1,0), float3(127.1, 311.7, 74.7)), dot(I2 + float3(1,1,0), float3(127.1, 311.7, 74.7)))) * 43758.5453);
float4 Lb = frac(sin(float4(dot(I2 + float3(0,0,1), float3(127.1, 311.7, 74.7)), dot(I2 + float3(1,0,1), float3(127.1, 311.7, 74.7)), dot(I2 + float3(0,1,1), float3(127.1, 311.7, 74.7)), dot(I2 + float3(1,1,1), float3(127.1, 311.7, 74.7)))) * 43758.5453);
float Fine = lerp(lerp(lerp(La.x, La.y, F2.x), lerp(La.z, La.w, F2.x), F2.y), lerp(lerp(Lb.x, Lb.y, F2.x), lerp(Lb.z, Lb.w, F2.x), F2.y), F2.z);
float Grit = frac(sin(dot(floor(P * 19.0), float3(12.9898, 78.233, 37.719))) * 43758.5453);
[loop] for (int i = 0; i < (int)Count; i++)
{
    float4 A = Cuts.Load(int3(i, 0, 0));
    // A split crushed open is told by its half length below 0.
    bool Split = A.w < 0.0;
    A.w = abs(A.w);
    float3 Q = P - A.xyz;
    float Reach = A.w * (1.0 + @END_SKEW@ + @TAIL_SHARE@) + 4.0;
    if (dot(Q, Q) > Reach * Reach) continue;
    float4 B = Cuts.Load(int3(i, 1, 0));
    float4 N = Cuts.Load(int3(i, 2, 0));
    float Out = dot(Q, N.xyz);
    if (abs(Out) > 1.5 + A.w * 0.6) continue;
    // The other side of a hand or an ear is as near, and faces away.
    if (dot(Facing, N.xyz) < 0.0) continue;
    // Each cut its own: a number from where it lies.
    float Seed = frac(sin(dot(A.xyz, float3(12.9898, 78.233, 37.719))) * 43758.5453) * 6.2832;
    if (Split)
    {
        // Round about its middle, its rim notched and torn out in a few short splits of unequal length.
        float2 Flat = float2(dot(Q, B.xyz), dot(Q, cross(N.xyz, B.xyz)));
        float Off = length(Flat);
        float Turn = atan2(Flat.y, Flat.x);
        float Tears = pow(saturate(0.5 + 0.5 * cos(@SPLIT_TEARS@ * Turn + Seed)), @SPLIT_TEAR_SHARP@) * (0.55 + 0.45 * sin(Turn * 1.7 + Seed * 3.0));
        float Round = B.w * (0.85 + 0.15 * sin(Turn * 2.0 + Seed) + @SPLIT_TEAR_LONG@ * max(Tears, 0.0));
        float Rough = B.w * @SPLIT_RAGGED@ * (Noise - 0.5 + 0.6 * (Fine - 0.5)) + @RAGGED_CM@ * (Grit - 0.5);
        Best = max(Best, Round + Rough - Off);
        float SplitDepth = floor(N.w + 0.0001) / 100.0;
        float SplitShare = frac(N.w + 0.0001);
        if (SplitDepth > 0.0 && SplitShare > 0.0) Groove = max(Groove, B.w * @SPLIT_GROOVE_SHARE@ * SplitShare * (0.8 + 0.4 * Noise) - Off);
        continue;
    }
    float T = dot(Q, B.xyz);
    float Along = abs(T);
    float Side = dot(Q, cross(N.xyz, B.xyz));
    // The ends: one longer than the other, as the blade came in and went out.
    float Skew = @END_SKEW@ * sin(Seed * 1.7);
    float Long = max(A.w * (T > 0.0 ? 1.0 + Skew : 1.0 - Skew), 0.01);
    float U = saturate(Along / Long);
    // Wider and narrower along it, and its middle line wandering, the more the further from the ends.
    float Vary = 1.0 + @WIDTH_VARY@ * (0.6 * sin(T * 1.3 / max(A.w, 0.5) * 3.0 + Seed) + 0.4 * sin(T * 2.9 + Seed * 2.3));
    float Wander = @MEANDER@ * B.w * (sin(T * 0.9 + Seed * 3.1) + 0.5 * sin(T * 2.2 + Seed)) * (1.0 - U * U);
    float Across = abs(Side - Wander);
    float Lens = B.w * sqrt(saturate(1.0 - U * U)) * max(Vary, 0.25);
    // Past each end the skin is torn on, a thin split narrowing to nothing.
    float Tail = B.w * @TAIL_WIDE@ * saturate(1.0 - (Along - Long) / max(Long * @TAIL_SHARE@, 0.01)) * step(Long * 0.7, Along);
    float Wide = max(Lens, Tail);
    float Ragged = B.w * (@RAGGED@ * (Noise - 0.5) + @RAGGED_FINE@ * (Fine - 0.5)) + @RAGGED_CM@ * (Grit - 0.5);
    float Past = max(Along - Long * (1.0 + @TAIL_SHARE@), 0.0);
    Best = max(Best, Wide > 0.0 ? Wide + Ragged * saturate(Wide / max(B.w * 0.3, 0.01)) - Across : -length(float2(Past, Across)));
    float Depth = floor(N.w + 0.0001) / 100.0;
    float Share = frac(N.w + 0.0001);
    if (Depth <= 0.0 || Share <= 0.0) continue;
    // The muscle tears more than the skin: a shorter opening, its edge more ragged and notched along the fibres. Short of
    // the bone it is a groove, narrower and shorter the shallower it goes.
    float Short = Long * (Depth >= 1.0 ? 0.85 : lerp(@GROOVE_LONG@, 0.85, Depth));
    float V = saturate(Along / Short);
    float Torn = 0.82 + 0.36 * Noise + 0.2 * (Fine - 0.5);
    float Gape = B.w * Share * (Depth >= 1.0 ? 1.0 : lerp(@GROOVE_WIDE@, 1.0, Depth)) * sqrt(saturate(1.0 - V * V)) * max(Vary, 0.25) * Torn;
    float In = Along < Short ? Gape - Across : -length(float2(Along - Short, Across));
    if (Depth >= 1.0) Deep = max(Deep, In); else Groove = max(Groove, In);
}
return float4(Best, Noise, Deep, Groove);
"""
for key, value in (("END_SKEW", CUT_END_SKEW), ("TAIL_SHARE", CUT_TAIL_SHARE), ("WIDTH_VARY", CUT_WIDTH_VARY), ("MEANDER", CUT_MEANDER),
                   ("TAIL_WIDE", CUT_TAIL_WIDE), ("GROOVE_LONG", GROOVE_LONG), ("GROOVE_WIDE", GROOVE_WIDE), ("RAGGED", CUT_RAGGED), ("RAGGED_FINE", CUT_RAGGED_FINE), ("RAGGED_CM", CUT_RAGGED_CM),
                   ("SPLIT_RAGGED", SPLIT_RAGGED), ("SPLIT_TEARS", SPLIT_TEARS), ("SPLIT_TEAR_LONG", SPLIT_TEAR_LONG), ("SPLIT_TEAR_SHARP", SPLIT_TEAR_SHARP), ("SPLIT_GROOVE_SHARE", SPLIT_GROOVE_SHARE)):
    CUT_CODE = CUT_CODE.replace("@%s@" % key, "%.3f" % value)

# How far inside the opening of the nearest cut to the bone a point of a bone is (cm, below 0 outside it), whatever way the
# skin over it faces: 1 on a bone not on the body (Masked 0), where everything is shown.
BONE_CODE = """
if (Masked < 0.5) return 1.0;
float Best = -100.0;
[loop] for (int i = 0; i < (int)Count; i++)
{
    float4 N = Cuts.Load(int3(i, 2, 0));
    // Only a cut to the bone (its depth, the whole part of w, 100) lays a bone bare.
    float Share = frac(N.w + 0.0001);
    if (N.w < 99.5 || Share <= 0.0) continue;
    float4 A = Cuts.Load(int3(i, 0, 0));
    float3 Q = P - A.xyz;
    float Under = -dot(Q, N.xyz);
    if (Under < -1.0 || Under > @DEEP@) continue;
    float4 B = Cuts.Load(int3(i, 1, 0));
    float Along = abs(dot(Q, B.xyz));
    float Across = abs(dot(Q, cross(N.xyz, B.xyz)));
    float Long = max(abs(A.w), 0.01);
    float Gape = max(B.w * Share, 0.3) * sqrt(saturate(1.0 - Along * Along / (Long * Long)));
    Best = max(Best, Along < Long ? Gape - Across : -length(float2(Along - Long, Across)));
}
return Best + @ROUND@;
""".replace("@DEEP@", "%.2f" % BONE_DEEP_CM).replace("@ROUND@", "%.2f" % BONE_ROUND_CM)

# Whether a point of the muscle's far side lies behind a cut: across the skin from it no further than its half length and
# MUSCLE_BACK_REACH_CM, and under it no deeper than MUSCLE_BACK_DEEP_CM.
# How deep under the skin at an open cut a point lies (cm), or -1 away from every cut.
MUSCLE_UNDER_CODE = """
float Most = -1.0;
[loop] for (int i = 0; i < (int)Count; i++)
{
    float4 A = Cuts.Load(int3(i, 0, 0));
    float4 N = Cuts.Load(int3(i, 2, 0));
    float3 Q = P - A.xyz;
    float Under = -dot(Q, N.xyz);
    if (Under < -2.0 || Under > @DEEP@) continue;
    if (length(Q + N.xyz * Under) < abs(A.w) + @REACH@) Most = max(Most, Under);
}
return Most;
"""

MUSCLE_BACK_CODE = """
[loop] for (int i = 0; i < (int)Count; i++)
{
    float4 A = Cuts.Load(int3(i, 0, 0));
    float4 N = Cuts.Load(int3(i, 2, 0));
    float3 Q = P - A.xyz;
    float Under = -dot(Q, N.xyz);
    if (Under < -2.0 || Under > @DEEP@) continue;
    if (length(Q + N.xyz * Under) < abs(A.w) + @REACH@) return 1.0;
}
return 0.0;
""".replace("@DEEP@", "%.2f" % MUSCLE_BACK_DEEP_CM).replace("@REACH@", "%.2f" % MUSCLE_BACK_REACH_CM)


def node(mat, kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        unreal.log_warning("OUT could not link %s to %s.%s" % (a.get_name(), b.get_name(), pin))


def blank_cuts():
    # The data texture's stand-in: what the materials are made with before the game gives them its own.
    return unreal.load_asset("/Engine/EngineResources/Black")


def cuts(mat, x, y, position=None, faces=True):
    """The nodes that say how far inside a cut the point drawn is, the wobble of the edge, and how far inside an opening in the muscle."""
    facing = node(mat, unreal.MaterialExpressionConstant3Vector, x - 250, y + 500)
    if faces:
        bind = node(mat, unreal.MaterialExpressionPreSkinnedNormal, x - 900, y + 600)
        u2 = node(mat, unreal.MaterialExpressionTextureCoordinate, x - 900, y + 700, coordinate_index=2)
        u3 = node(mat, unreal.MaterialExpressionTextureCoordinate, x - 900, y + 800, coordinate_index=3)
        first = node(mat, unreal.MaterialExpressionComponentMask, x - 800, y + 700, r=False, g=True, b=False, a=False)
        there = node(mat, unreal.MaterialExpressionAppendVector, x - 600, y + 750)
        piece = node(mat, unreal.MaterialExpressionScalarParameter, x - 700, y + 900, parameter_name="OnPiece", default_value=0.0)
        either = node(mat, unreal.MaterialExpressionLinearInterpolate, x - 400, y + 600)
        facing = node(mat, unreal.MaterialExpressionVertexInterpolator, x - 250, y + 600)
        link(u2, first, "")
        link(first, there, "A")
        link(u3, there, "B")
        link(bind, either, "A")
        link(there, either, "B")
        link(piece, either, "Alpha")
        link(either, facing, "")
    if position is None:
        bind = node(mat, unreal.MaterialExpressionPreSkinnedPosition, x - 900, y)
        u1 = node(mat, unreal.MaterialExpressionTextureCoordinate, x - 900, y + 120, coordinate_index=1)
        u2 = node(mat, unreal.MaterialExpressionTextureCoordinate, x - 900, y + 220, coordinate_index=2)
        three = node(mat, unreal.MaterialExpressionAppendVector, x - 700, y + 150)
        deep = node(mat, unreal.MaterialExpressionComponentMask, x - 800, y + 220, r=True, g=False, b=False, a=False)
        at = node(mat, unreal.MaterialExpressionVectorParameter, x - 900, y + 320, parameter_name="PieceAt")
        there = node(mat, unreal.MaterialExpressionAdd, x - 550, y + 180)
        piece = node(mat, unreal.MaterialExpressionScalarParameter, x - 700, y + 420, parameter_name="OnPiece", default_value=0.0)
        either = node(mat, unreal.MaterialExpressionLinearInterpolate, x - 400, y)
        across = node(mat, unreal.MaterialExpressionVertexInterpolator, x - 250, y)
        link(u1, three, "A")
        link(u2, deep, "")
        link(deep, three, "B")
        link(three, there, "A")
        link(at, there, "B")
        link(bind, either, "A")
        link(there, either, "B")
        link(piece, either, "Alpha")
        link(either, across, "")
        position = across
    data = node(mat, unreal.MaterialExpressionTextureObjectParameter, x - 250, y + 150, parameter_name="Cuts", texture=blank_cuts())
    count = node(mat, unreal.MaterialExpressionScalarParameter, x - 250, y + 350, parameter_name="CutCount", default_value=0.0)
    code = node(mat, unreal.MaterialExpressionCustom, x, y)
    pins = []
    for name in ("P", "Cuts", "Count", "Facing"):
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        pins.append(pin)
    code.set_editor_property("inputs", pins)
    code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
    code.set_editor_property("code", CUT_CODE)
    link(position, code, "P")
    link(data, code, "Cuts")
    link(count, code, "Count")
    link(facing, code, "Facing")
    inside = node(mat, unreal.MaterialExpressionComponentMask, x + 200, y, r=True, g=False, b=False, a=False)
    noise = node(mat, unreal.MaterialExpressionComponentMask, x + 200, y + 120, r=False, g=True, b=False, a=False)
    deep = node(mat, unreal.MaterialExpressionComponentMask, x + 200, y + 240, r=False, g=False, b=True, a=False)
    link(code, inside, "")
    link(code, noise, "")
    link(code, deep, "")
    groove = node(mat, unreal.MaterialExpressionComponentMask, x + 200, y + 360, r=False, g=False, b=False, a=True)
    link(code, groove, "")
    MADE[mat.get_name()] = (position, data, groove)
    return inside, noise, deep


# The place and the data texture each material's cuts were read with, for more code over the same cuts.
MADE = {}


def inside_at(mat):
    return MADE[mat.get_name()][0]


def cuts_data(mat):
    return MADE[mat.get_name()][1]


def shape(mat, x, y, line, **pins):
    """A line of code over some nodes."""
    code = node(mat, unreal.MaterialExpressionCustom, x, y)
    inputs = []
    for name in pins:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        inputs.append(pin)
    code.set_editor_property("inputs", inputs)
    code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
    code.set_editor_property("code", line)
    for name, e in pins.items():
        link(e, code, name)
    return code


# The rounded lips of a cut as a rise of the skin (cm) by how far outside the edge a point is, turned into the way the
# surface faces (in its tangent space) from how that rise changes across the screen: up to a crest out from the edge, down
# into the opening.
LIP_NORMAL_TEMPLATE = """
float X = -D;
float H = @SWELL@ * smoothstep(-0.05, @CREST@, X) * (1.0 - smoothstep(@CREST@, @CREST@ * 3.0, X)) - @DROP@ * saturate(D / 0.25);
float3 Px = ddx(WP); float3 Py = ddy(WP);
float Hx = ddx(H); float Hy = ddy(H);
float3 R1 = cross(Py, VN); float3 R2 = cross(VN, Px);
float Det = dot(Px, R1);
float3 G = sign(Det) * (Hx * R1 + Hy * R2);
return normalize(abs(Det) * VN - G);
"""


def lip_code(drop):
    # The blood over the opening lies flat over it (drop 0): tipped in with the lips, it caught the sky like glass.
    return LIP_NORMAL_TEMPLATE.replace("@SWELL@", "%.3f" % LIP_SWELL_CM).replace("@CREST@", "%.3f" % LIP_CREST_CM).replace("@DROP@", "%.3f" % drop)


def lip_normal(mat, x, y, inside, tangent_space=True, drop=LIP_DROP_CM):
    wp = node(mat, unreal.MaterialExpressionWorldPosition, x - 300, y)
    wp.set_editor_property("world_position_shader_offset", unreal.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE)
    vn = node(mat, unreal.MaterialExpressionVertexNormalWS, x - 300, y + 100)
    bent = shape(mat, x, y, lip_code(drop), D=inside, WP=wp, VN=vn)
    bent.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    tangent = node(mat, unreal.MaterialExpressionTransform, x + 250, y,
                   transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_WORLD,
                   transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_TANGENT)
    link(bent, tangent, "")
    return tangent if tangent_space else bent


def colour(mat, x, y, value):
    return node(mat, unreal.MaterialExpressionConstant3Vector, x, y, constant=value)


def number(mat, x, y, value):
    return node(mat, unreal.MaterialExpressionConstant, x, y, r=value)


def fresh(path):
    if assets.does_asset_exist(path):
        assets.delete_asset(path)


def save(asset):
    assets.save_loaded_asset(asset)
    unreal.log_warning("OUT saved %s" % asset.get_path_name())


# ---- the skin that opens
chains = []
for leaf in SKINS:
    chain = []
    step = unreal.load_asset(leaf)
    while isinstance(step, unreal.MaterialInstanceConstant):
        chain.append(step)
        step = step.get_editor_property("parent")
    chains.append(chain)
    master = step
for chain in chains:
    for step in chain:
        fresh("%s/%s_Open" % (FOLDER, step.get_name()))
fresh(FOLDER + "/M_AedirSkinOpen")
skin = assets.duplicate_asset(master.get_path_name().split(".")[0], FOLDER + "/M_AedirSkinOpen")
whole = lib.get_material_property_input_node(skin, unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)
skin.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
skin.set_editor_property("two_sided", True)
inside, wobble, _ = cuts(skin, 2600, 2600)
side = node(skin, unreal.MaterialExpressionTwoSidedSign, 2500, 3200)
# The raw lip, of uneven width along the edge; past it the skin the blow bruised and grazed, in patches, fading out.
LIP_WIDTH = "lerp(%.3f, %.3f, N)" % (LIP_MIN_CM, LIP_MAX_CM)
cover = shape(skin, 3000, 2600, "return D > 0.0 || Side < 0.0 ? 1.0 : max(saturate((1.0 + D / %s) * 1.5) * %.3f, pow(saturate(1.0 + D / %.3f), 1.5) * %.3f * saturate(N * 1.6 - 0.15));"
              % (LIP_WIDTH, LIP_MOST, RIM_CM, RIM_MOST), D=inside, Side=side, N=wobble)
# Where a limb came off, the body's own skin round the joint is hidden: the limb's hidden bones draw it out to a point far
# off. The stump wears a copy of it as it lay (AedirSever). Each place is a joint, its radius, the way down the limb, how
# far it reaches back from the joint, and (in SeverBeyond) how far past it.
SEVER_ZONE_CODE = """
if (Hides <= 0.0) return 0.0;
float4 J[4] = { J0, J1, J2, J3 };
float4 A[4] = { A0, A1, A2, A3 };
float Out[4] = { Beyond.x, Beyond.y, Beyond.z, Beyond.w };
for (int i = 0; i < 4; ++i)
{
    if (J[i].w <= 0.0) continue;
    float3 From = P - J[i].xyz;
    float Along = dot(From, A[i].xyz);
    if (Along > -A[i].w && Along < Out[i] && dot(From - A[i].xyz * Along, From - A[i].xyz * Along) < J[i].w * J[i].w) return 1.0;
}
return 0.0;
"""
zone_pins = {"P": inside_at(skin), "Hides": node(skin, unreal.MaterialExpressionScalarParameter, 2300, 3600, parameter_name="SeverHides", default_value=0.0),
             "Beyond": node(skin, unreal.MaterialExpressionVectorParameter, 2300, 3700, parameter_name="SeverBeyond", default_value=unreal.LinearColor(0, 0, 0, 0))}
for i in range(4):
    zone_pins["J%d" % i] = node(skin, unreal.MaterialExpressionVectorParameter, 2300, 3800 + i * 100, parameter_name="SeverJoint%d" % i, default_value=unreal.LinearColor(0, 0, 0, 0))
    zone_pins["A%d" % i] = node(skin, unreal.MaterialExpressionVectorParameter, 2300, 4200 + i * 100, parameter_name="SeverAxis%d" % i, default_value=unreal.LinearColor(0, 0, 1, 0))
zone = node(skin, unreal.MaterialExpressionCustom, 2600, 3700)
zone_inputs = []
for name in zone_pins:
    pin = unreal.CustomInput()
    pin.set_editor_property("input_name", name)
    zone_inputs.append(pin)
zone.set_editor_property("inputs", zone_inputs)
zone.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT1)
zone.set_editor_property("code", SEVER_ZONE_CODE)
for name, e in zone_pins.items():
    link(e, zone, name, "RGBA" if name.startswith(("J", "A", "B")) else "")
raw = node(skin, unreal.MaterialExpressionMakeMaterialAttributes, 3000, 2850)
red = shape(skin, 2800, 2900, "if (Side < 0.0) return Inside; float3 Round = lerp(Bruise, Graze, saturate((N - 0.55) * 4.0)); float W = %s; return lerp(Round, lerp(Swollen, Lip, saturate(1.0 + D / (W * 0.45))), saturate(1.0 + D / W));" % LIP_WIDTH,
            Side=side, D=inside, N=wobble, Inside=colour(skin, 2500, 2800, SKIN_INSIDE), Lip=colour(skin, 2500, 2950, LIP), Swollen=colour(skin, 2500, 3250, LIP_SWOLLEN),
            Bruise=colour(skin, 2500, 3050, RIM_BRUISE), Graze=colour(skin, 2500, 3150, RIM_GRAZE))
red.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
link(red, raw, "BaseColor")
link(shape(skin, 2700, 3000, "return D > -0.3 ? 0.2 : 0.5;", D=inside), raw, "Roughness")
link(lip_normal(skin, 2600, 3400, inside, skin.get_editor_property("tangent_space_normal")), raw, "Normal")
# Not the face's: its inside would show behind the eyelids and the lips, and to an eye inside the head.
lined = node(skin, unreal.MaterialExpressionScalarParameter, 2500, 3300, parameter_name="InsideDrawn", default_value=0.0)
link(shape(skin, 2800, 3100, "return Side < 0.0 && D <= 0.0 && Gone <= 0.0 ? Lined : 0.0;", Side=side, D=inside, Lined=lined, Gone=zone), raw, "OpacityMask")
both = node(skin, unreal.MaterialExpressionBlendMaterialAttributes, 3300, 2600)
link(whole, both, "A")
link(raw, both, "B")
link(shape(skin, 3150, 2700, "return max(Cover, Gone);", Cover=cover, Gone=zone), both, "Alpha")
lib.connect_material_property(both, "", unreal.MaterialProperty.MP_MATERIAL_ATTRIBUTES)
lib.recompile_material(skin)
save(skin)
copies = {}
for chain in chains:
    parent = skin
    for step in reversed(chain):
        # The body's and the face's skins hang from the same one higher up.
        if step.get_name() in copies:
            parent = copies[step.get_name()]
            continue
        copy = copies[step.get_name()] = assets.duplicate_asset(step.get_path_name().split(".")[0], "%s/%s_Open" % (FOLDER, step.get_name()))
        lib.set_material_instance_parent(copy, parent)
        if step.get_path_name().split(".")[0] == SKINS[0]:
            lib.set_material_instance_scalar_parameter_value(copy, "InsideDrawn", 1.0)
        lib.update_material_instance(copy)
        save(copy)
        parent = copy

# ---- the muscle
fresh(FOLDER + "/M_AedirMuscle")
muscle = tools.create_asset("M_AedirMuscle", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
muscle.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
muscle.set_editor_property("two_sided", True)
inside, noise, deep = cuts(muscle, -800, 400, None, False)
side = node(muscle, unreal.MaterialExpressionTwoSidedSign, -600, 900)
groove = MADE[muscle.get_name()][2]
# 1 at the edge of an opening or a groove in the muscle (and in the groove), 0 away from it.
lip = shape(muscle, -600, 250, "return Side < 0.0 ? 0.0 : saturate(1.0 + max(Deep, Groove) / %.3f);" % MUSCLE_LIP_CM, Deep=deep, Groove=groove, Side=side)
picture = node(muscle, unreal.MaterialExpressionTextureSample, -900, -300, texture=unreal.load_asset(FOLDER + "/T_AnatomyMuscle_A"))
bumps = node(muscle, unreal.MaterialExpressionTextureSample, -900, 0, texture=unreal.load_asset(FOLDER + "/T_AnatomyMuscle_N"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
tinted = node(muscle, unreal.MaterialExpressionMultiply, -600, -300)
link(picture, tinted, "A", "RGB")
link(colour(muscle, -800, -150, MUSCLE_TINT), tinted, "B")
# Soaked in blood under a cut: all of it in patches, thickest in the cut and at the lips of a deep one, darkest where it
# has clotted in the hollows (where the picture is darkest) and in the cut itself.
wet = shape(muscle, -450, 0, "return max(lerp(%.3f, %.3f, saturate((Noise - 0.3) * 2.0 + 0.5 * saturate(D / 0.6))), Lip * %.3f);" % (MUSCLE_BLOOD_MIN, MUSCLE_BLOOD_MAX, MUSCLE_LIP_BLOOD), Noise=noise, D=inside, Lip=lip)
gore = shape(muscle, -450, -100, "return lerp(Blood, Clot, saturate(saturate(1.0 - dot(Picture, float3(0.6, 0.3, 0.1)) * 2.5) * 0.7 + 0.3 * saturate(D / 0.8) + saturate(G / %.3f)));" % GROOVE_FALL_CM,
             Blood=colour(muscle, -650, -150, MUSCLE_BLOOD), Clot=colour(muscle, -650, -50, MUSCLE_CLOT), Picture=picture, D=inside, G=groove)
gore.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
bloody = node(muscle, unreal.MaterialExpressionLinearInterpolate, -250, -300)
link(tinted, bloody, "A")
link(gore, bloody, "B")
link(wet, bloody, "Alpha")
# Down a groove it is darker the deeper in, as the light does not reach.
shade = shape(muscle, -450, 250, "return Side < 0.0 ? %.3f : lerp(0.45, 1.0, saturate(D / 0.45)) * lerp(1.0, %.3f, Lip) * lerp(1.0, %.3f, saturate(G / %.3f));"
              % (MUSCLE_INSIDE_SHADE, MUSCLE_LIP_SHADE, GROOVE_DARKEST, GROOVE_FALL_CM), D=inside, Lip=lip, Side=side, G=groove)
shaded = node(muscle, unreal.MaterialExpressionMultiply, -50, -300)
link(bloody, shaded, "A")
link(shade, shaded, "B")
under = shape(muscle, -150, -700, MUSCLE_UNDER_CODE.replace("@DEEP@", "%.2f" % MUSCLE_BACK_DEEP_CM).replace("@REACH@", "%.2f" % MUSCLE_BACK_REACH_CM),
              P=inside_at(muscle), Cuts=cuts_data(muscle), Count=node(muscle, unreal.MaterialExpressionScalarParameter, -350, -700, parameter_name="CutCount", default_value=0.0))
# 1 for the flesh inside, seen through a cut: the muscle's inside, and the outside of a muscle deeper down.
inner = shape(muscle, 50, -650, "return Side < 0.0 ? 1.0 : max(saturate(D / %.3f), saturate((Under - %.3f) / %.3f));" % (MUSCLE_INNER_FADE_CM, MUSCLE_INNER_FROM_CM, MUSCLE_INNER_FADE_CM),
              Side=side, Under=under, D=inside)
flesh_in = shape(muscle, -100, -450, "return lerp(min(Meat.r, %.3f) * float3(%.3f, %.3f, %.3f), Blood, %.3f) * %.3f;" % ((MUSCLE_INSIDE_RED_MOST,) + MUSCLE_INSIDE_HUE + (MUSCLE_INSIDE_BLOOD, MUSCLE_INSIDE_SHADE)),
                 Meat=tinted, Blood=colour(muscle, -300, -500, MUSCLE_BLOOD))
flesh_in.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
# Lit by the sun the facets of the shells show each its own shade; the flesh inside takes little of it and is seen by its
# own light (below), even all over.
raw_inside = shape(muscle, 50, -450, "return lerp(Lit, Flesh * %.3f, Inner);" % MUSCLE_INNER_SUNLIT, Inner=inner, Flesh=flesh_in, Lit=shaded)
raw_inside.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(raw_inside, "", unreal.MaterialProperty.MP_BASE_COLOR)
cut_light = node(muscle, unreal.MaterialExpressionScalarParameter, 50, -650, parameter_name="CutLight", default_value=0.0)
glow = shape(muscle, 250, -550, "return Seen * Light * Exposure * Inner;", Inner=inner, Seen=flesh_in, Light=cut_light,
             Exposure=node(muscle, unreal.MaterialExpressionEyeAdaptationInverse, 50, -750))
glow.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.connect_material_property(bumps, "RGB", unreal.MaterialProperty.MP_NORMAL)
lib.connect_material_property(shape(muscle, -250, 100, "return lerp(lerp(%.3f, %.3f, W), %.3f, Inner);" % (MUSCLE_ROUGH_DRY, MUSCLE_ROUGH_WET, MUSCLE_INNER_ROUGH), W=wet, Inner=inner), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.connect_material_property(shape(muscle, -250, 250, "return lerp(0.5, %.3f, Inner);" % MUSCLE_INNER_SPECULAR, Inner=inner), "", unreal.MaterialProperty.MP_SPECULAR)
# Open where a deep cut is. Its inside is drawn behind a cut: the muscle has gaps, and through one the world behind the body
# would show. Nowhere else, or it shows where the muscle comes out through the skin as the body folds.
many = node(muscle, unreal.MaterialExpressionScalarParameter, -500, 600, parameter_name="CutCount", default_value=0.0)
behind = shape(muscle, -500, 700, MUSCLE_BACK_CODE, P=inside_at(muscle), Cuts=cuts_data(muscle), Count=many)
# Where the muscle model stands out past the skin (on the face it is not fitted to it), it is not drawn, inside or out: it
# would stand in front of the skin round a cut as a sheet. Above the skin at the cut by more than MUSCLE_ABOVE_SKIN_CM is out.
drawn = shape(muscle, -250, 450, "return Under > -%.2f && ((D > -%.2f && Deep <= 0.0) || (Side < 0.0 && Count > 0.5 && Behind > 0.5)) ? 1.0 : 0.0;" % (MUSCLE_ABOVE_SKIN_CM, MUSCLE_ROUND_CM),
              D=inside, Deep=deep, Count=many, Side=side, Behind=behind, Under=under)
lib.connect_material_property(drawn, "", unreal.MaterialProperty.MP_OPACITY_MASK)
lib.set_material_usage(muscle, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
lib.recompile_material(muscle)
save(muscle)

# ---- flesh cut across: bundles of muscle, the pale skin between them, and the grain of the fibres, wet; round its edge (the
# vertex colour's red, 1 at the skin's cut edge, 0 inside the rim) the skin cut through and the yellow fat under it. The
# surface is uneven: the bundles bulge between their seams.
BUNDLES_CORE = """
float3 Best = float3(9.0, 9.0, 0.0);
float3 Bent = P + 0.45 * sin(P.yzx * 1.9 + 1.3) + 0.2 * sin(P.zxy * 4.3) + 0.08 * sin(P.yzx * 11.0);
float3 C = Bent * 0.8; float3 I = floor(C); float3 F = frac(C);
[loop] for (int x = -1; x <= 1; x++) [loop] for (int y = -1; y <= 1; y++) [loop] for (int z = -1; z <= 1; z++)
{
    float3 O = float3(x, y, z);
    float3 H = frac(sin(float3(dot(I + O, float3(127.1, 311.7, 74.7)), dot(I + O, float3(269.5, 183.3, 246.1)), dot(I + O, float3(113.5, 271.9, 124.6)))) * 43758.5453);
    float D = length(O + H * 0.85 - F);
    if (D < Best.x) { Best.y = Best.x; Best.x = D; Best.z = H.x; } else if (D < Best.y) { Best.y = D; }
}
float Grain = frac(sin(dot(floor(Bent * 22.0), float3(12.9898, 78.233, 37.719))) * 43758.5453);
float Between = 1.0 - smoothstep(0.0, 0.14, Best.y - Best.x);
float Blood = saturate(0.5 + 0.35 * sin(Bent.x * 1.1 + 0.7) + 0.35 * sin(Bent.y * 1.3 + Bent.z * 0.9));
float Fat = smoothstep(0.12, 0.3, Rim);
"""
BUNDLES = BUNDLES_CORE + """
float3 Meat = lerp(float3(0.08, 0.005, 0.005), float3(0.17, 0.016, 0.013), Best.z) * (0.8 + 0.35 * Grain);
float3 Seen = lerp(Meat, float3(0.22, 0.07, 0.055), Between * 0.25 * (1.0 - Blood));
// Blood over all of it, pooled in the seams between the bundles, darker where it has clotted.
float3 Shed = lerp(float3(0.07, 0.0025, 0.002), float3(0.025, 0.002, 0.0015), saturate(Between * 0.8 + Grain * 0.3));
float3 Flesh = lerp(Seen, Shed, lerp(@LEAST@, @MOST@, saturate(Blood + Between * 0.5)));
// The rim: the skin cut through outermost, the fat under it, flecked with blood.
float3 Edge = Rim > @SKIN@ ? @DERMIS@ : lerp(@FAT@, @FAT@ * 0.7, Grain);
Edge = lerp(Edge, float3(0.07, 0.0025, 0.002), saturate(Blood * 0.6 + Grain * 0.4 - 0.35) * @FATBLOOD@);
return lerp(Flesh, Edge, Fat);
"""
BUNDLES = (BUNDLES.replace("@LEAST@", "%.3f" % FLESH_BLOOD_MIN).replace("@MOST@", "%.3f" % FLESH_BLOOD_MAX).replace("@SKIN@", "%.3f" % CUT_SKIN_SHARE)
           .replace("@DERMIS@", "float3(%.3f, %.3f, %.3f)" % (CUT_DERMIS.r, CUT_DERMIS.g, CUT_DERMIS.b)).replace("@FAT@", "float3(%.3f, %.3f, %.3f)" % (CUT_FAT.r, CUT_FAT.g, CUT_FAT.b))
           .replace("@FATBLOOD@", "%.3f" % CUT_FAT_BLOOD))
# Its unevenness: the bundles stand up between their seams, the fat lies flat; the rise (cm) turned into the way the
# surface faces from how it changes across the screen.
BUNDLES_NORMAL = BUNDLES_CORE + """
float Rise = @BULGE@ * ((1.0 - Between) * 0.7 + Grain * 0.3) * (1.0 - Fat);
float3 Px = ddx(WP); float3 Py = ddy(WP);
float Hx = ddx(Rise); float Hy = ddy(Rise);
float3 R1 = cross(Py, VN); float3 R2 = cross(VN, Px);
float Det = dot(Px, R1);
float3 G = sign(Det) * (Hx * R1 + Hy * R2);
return normalize(abs(Det) * VN - G);
""".replace("@BULGE@", "%.3f" % CUT_BULGE_CM)
fresh(FOLDER + "/M_AedirMuscleCut")
flesh = tools.create_asset("M_AedirMuscleCut", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
flesh.set_editor_property("two_sided", True)
flesh.set_editor_property("tangent_space_normal", False)
flesh_at = node(flesh, unreal.MaterialExpressionLocalPosition, -700, 0)
rim = node(flesh, unreal.MaterialExpressionComponentMask, -700, 150, r=True, g=False, b=False, a=False)
link(node(flesh, unreal.MaterialExpressionVertexColor, -900, 150), rim, "")
meat = shape(flesh, -400, 0, BUNDLES, P=flesh_at, Rim=rim)
meat.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(meat, "", unreal.MaterialProperty.MP_BASE_COLOR)
flesh_wp = node(flesh, unreal.MaterialExpressionWorldPosition, -700, 400)
flesh_wp.set_editor_property("world_position_shader_offset", unreal.WorldPositionIncludedOffsets.WPT_CAMERA_RELATIVE)
uneven = shape(flesh, -400, 400, BUNDLES_NORMAL, P=flesh_at, Rim=rim, WP=flesh_wp, VN=node(flesh, unreal.MaterialExpressionVertexNormalWS, -700, 500))
uneven.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(uneven, "", unreal.MaterialProperty.MP_NORMAL)
lib.connect_material_property(shape(flesh, -400, 250, "return lerp(%.3f, %.3f, smoothstep(0.12, 0.3, Rim));" % (CUT_FLESH_ROUGH, CUT_FAT_ROUGH), Rim=rim), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(flesh)
save(flesh)

# ---- a bone's cut end
fresh(FOLDER + "/M_AedirBoneCut")
bone = tools.create_asset("M_AedirBoneCut", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
bone.set_editor_property("two_sided", True)
where = node(bone, unreal.MaterialExpressionLocalPosition, -900, 0)
pores = node(bone, unreal.MaterialExpressionNoise, -650, 0, scale=6.0, levels=3, output_min=0.0, output_max=1.0)
link(where, pores, "")
mix = node(bone, unreal.MaterialExpressionLinearInterpolate, -350, 0)
link(colour(bone, -650, 250, BONE_END), mix, "A")
link(colour(bone, -650, 400, BONE_END_BLOOD), mix, "B")
link(shape(bone, -500, 100, "return saturate(%.3f + Pores * 1.2);" % BONE_END_BLOOD_LEAST, Pores=pores), mix, "Alpha")
lib.connect_material_property(mix, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(number(bone, -350, 250, 0.25), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(bone)
save(bone)

# ---- the bones: their own pictures, under blood; on the body drawn only where a cut is open to them (Masked 1, set by the
# game), on a piece cut off or a stump all of them (their ends stand out of the flesh)
BONE_SLOTS = {}
for slot in unreal.load_asset(FOLDER + "/SK_AnatomyBones").get_editor_property("materials"):
    BONE_SLOTS[str(slot.get_editor_property("material_slot_name"))] = None
for called in BONE_SLOTS:
    fresh("%s/MI_AedirBone_%s" % (FOLDER, called))
fresh(FOLDER + "/M_AedirBone")
bare = tools.create_asset("M_AedirBone", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
bare.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
look = node(bare, unreal.MaterialExpressionTextureSampleParameter2D, -1100, -300, parameter_name="Picture", texture=unreal.load_asset("/Engine/EngineResources/WhiteSquareTexture"))
own = node(bare, unreal.MaterialExpressionVectorParameter, -1100, -100, parameter_name="Tint", default_value=BONE_TINT)
pale = node(bare, unreal.MaterialExpressionMultiply, -850, -250)
link(look, pale, "A", "RGB")
link(own, pale, "B")
where = node(bare, unreal.MaterialExpressionPreSkinnedPosition, -1300, 200)
bone_place = node(bare, unreal.MaterialExpressionVertexInterpolator, -1000, 400)
link(where, bone_place, "")
patches = node(bare, unreal.MaterialExpressionNoise, -1100, 150, scale=0.35, levels=3, output_min=0.0, output_max=1.0)
link(bone_place, patches, "")
stained = node(bare, unreal.MaterialExpressionLinearInterpolate, -500, -250)
link(pale, stained, "A")
link(colour(bare, -800, -50, BONE_BLOOD), stained, "B")
link(shape(bare, -800, 100, "return lerp(%.3f, %.3f, smoothstep(0.3, 0.7, N));" % (BONE_BLOOD_MIN, BONE_BLOOD_MAX), N=patches), stained, "Alpha")
lib.connect_material_property(stained, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(number(bare, -500, 0, 0.2), "", unreal.MaterialProperty.MP_ROUGHNESS)
masked = node(bare, unreal.MaterialExpressionScalarParameter, -1000, 500, parameter_name="Masked", default_value=0.0)
bone_cuts = node(bare, unreal.MaterialExpressionTextureObjectParameter, -1000, 600, parameter_name="Cuts", texture=blank_cuts())
bone_count = node(bare, unreal.MaterialExpressionScalarParameter, -1000, 700, parameter_name="CutCount", default_value=0.0)
open_to = shape(bare, -600, 450, BONE_CODE, P=bone_place, Cuts=bone_cuts, Count=bone_count, Masked=masked)
lib.connect_material_property(open_to, "", unreal.MaterialProperty.MP_OPACITY_MASK)
bare.set_editor_property("opacity_mask_clip_value", 0.0)
lib.set_material_usage(bare, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
lib.recompile_material(bare)
save(bare)
for called in BONE_SLOTS:
    was = unreal.load_asset("/Game/Characters/MaleSkeleton/Materials/%s" % called)
    if called in ("UpperTeeth", "LowerTeeth") or not was:
        BONE_SLOTS[called] = was
        continue
    mine = tools.create_asset("MI_AedirBone_%s" % called, FOLDER, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    lib.set_material_instance_parent(mine, bare)
    picture = None
    if isinstance(was, unreal.MaterialInstance):
        for t in was.get_editor_property("texture_parameter_values"):
            if str(t.parameter_info.name) == "DiffuseColorMap" and t.parameter_value:
                picture = t.parameter_value
    if picture:
        lib.set_material_instance_texture_parameter_value(mine, "Picture", picture)
    else:
        # No picture of its own (cartilage, discs): its plain colour, paled as the bone's is.
        plain = lib.get_material_instance_vector_parameter_value(was, "DiffuseColor")
        lib.set_material_instance_vector_parameter_value(mine, "Tint", unreal.LinearColor(plain.r * BONE_TINT.r, plain.g * BONE_TINT.g, plain.b * BONE_TINT.b, 1.0))
    lib.update_material_instance(mine)
    save(mine)
    BONE_SLOTS[called] = mine

# ---- the blood on the skin: thick, dark and wet, drying dark and dull; thin over an open cut and its lips
import re
THIN_CODE = "return A * lerp(1.0, %.3f, saturate((D - %.3f) / %.3f));" % (BLOOD_OVER_CUT, BLOOD_FILL_CM, BLOOD_THIN_CM)
blood = unreal.load_asset("/Game/Aedir/Materials/M_AedirBloodSkin")
mine = [e for e in unreal.ObjectIterator(unreal.MaterialExpression) if e.get_typed_outer(unreal.Material) == blood]
known = [e for e in mine if isinstance(e, unreal.MaterialExpressionCustom) and "Cuts.Load" in str(e.get_editor_property("code"))]
if known:
    # Thinned by an earlier run: only the code that reads the cuts, and how it thins the blood, are brought up to date.
    for code in known:
        code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
        code.set_editor_property("code", CUT_CODE)
    for code in mine:
        if isinstance(code, unreal.MaterialExpressionCustom) and str(code.get_editor_property("code")).startswith(("return A * lerp(1.0,", "float Lip = lerp(1.0,")):
            code.set_editor_property("code", THIN_CODE)
else:
    place = [e for e in mine if isinstance(e, unreal.MaterialExpressionVertexInterpolator)][0]
    amount = lib.get_material_property_input_node(blood, unreal.MaterialProperty.MP_OPACITY)
    inside, _, _ = cuts(blood, 200, 900, place)
    thin = shape(blood, 600, 900, THIN_CODE, A=amount, D=inside)
    lib.connect_material_property(thin, "", unreal.MaterialProperty.MP_OPACITY)
# How much it reflects: at the engine's default its sheen under an open sky went milky white all over it.
sheen = lib.get_material_property_input_node(blood, unreal.MaterialProperty.MP_SPECULAR)
if not sheen:
    sheen = node(blood, unreal.MaterialExpressionConstant, 600, 1350)
    lib.connect_material_property(sheen, "", unreal.MaterialProperty.MP_SPECULAR)
if isinstance(sheen, unreal.MaterialExpressionConstant):
    sheen.set_editor_property("r", BLOOD_SPECULAR)
# Its colours, sheen and thickness, as blood_look.py built the material (its fresh and dried colour, their roughness, and
# the opacity over all), and in the code that shapes it: as thick at the least wound as BLOOD_LEAST_SHARE (the game gives
# no wound less than 0.2), and its runs as thick as the blood round the wound.
by_name = {e.get_name(): e for e in mine}
by_name["MaterialExpressionConstant3Vector_0"].set_editor_property("constant", BLOOD_FRESH)
by_name["MaterialExpressionConstant3Vector_1"].set_editor_property("constant", BLOOD_DRIED)
by_name["MaterialExpressionConstant_0"].set_editor_property("r", BLOOD_FRESH_ROUGHNESS)
by_name["MaterialExpressionConstant_1"].set_editor_property("r", BLOOD_DRIED_ROUGHNESS)
by_name["MaterialExpressionMultiply_0"].set_editor_property("const_b", BLOOD_OPACITY)
shaper = by_name["MaterialExpressionCustom_0"]
shaped = re.sub(r"saturate\(max\(Spot, Run \* [\d.]+\)\) \* saturate\(D\.x \* [\d.]+\)",
                "saturate(max(Spot, Run * %.2f)) * saturate(D.x * %.2f)" % (BLOOD_RUN_SHARE, BLOOD_LEAST_SHARE / 0.2), str(shaper.get_editor_property("code")))
if "D.x * %.2f" % (BLOOD_LEAST_SHARE / 0.2) not in shaped:
    unreal.log_error("OUT the blood's thickness was not found in its code")
# Round a cut its blood wells out all along it (the last row: the way it runs and half its length), not round its middle
# alone, and its runs start from all along its lips.
if "Data.Load(int3(i, 7, 0))" not in shaped:
    for old, new in (("    float3 Q = P - W.xyz;\n", "    float3 Q = P - W.xyz;\n"
                      "    float4 Cut = Data.Load(int3(i, 7, 0));\n"
                      "    float Half = max(Cut.w, 0.0);\n"
                      "    float3 Qc = Q - Cut.xyz * clamp(dot(Q, Cut.xyz), -Half, Half);\n"
                      "    float Brim = Half > 0.0 ? 1.0 : 1.0;\n"),
                     ("if (length(Q) > Reach", "if (length(Qc) > Reach"),
                     ("length(Q) / (W.w * (0.7", "length(Qc) / (W.w * Brim * (0.7"),
                     ("saturate(length(Q) / max(W.w, 0.01))", "saturate(length(Qc) / max(W.w * Brim, 0.01))"),
                     ("        float Down = dot(Q, Way);\n        float Across = abs(dot(Q, Side));\n",
                      "        float Cross = dot(Cut.xyz, Side);\n"
                      "        float3 Qr = Q - Cut.xyz * clamp(abs(Cross) > 0.2 ? dot(Q, Side) / Cross : dot(Q, Cut.xyz), -Half, Half);\n"
                      "        float Down = dot(Qr, Way);\n        float Across = abs(dot(Qr, Side));\n")):
        if shaped.count(old) != 1:
            unreal.log_error("OUT the blood's code has no %s" % old.strip())
        shaped = shaped.replace(old, new)
# A few runs to each way the blood ran, each leaving from its own point along the cut's lower lip (never above the cut nor
# past its ends), a main one long and thick and the rest shorter and thinner, wide at the lip and narrowing as they go.
RUNS_CODE = """        // Runs from the lower lip
        float Deep = abs(dot(Q, Nn.xyz));
        int Runs = (int)clamp(floor(@LEAST@ + Half * @PERCM@), @LEAST@, @MOST@);
        float R = 0;
        [loop] for (int k = 0; k < Runs; k++)
        {
            float H1 = frac(sin(D.w * 12.9898 + s * 4.1414 + k * 78.233) * 43758.5453);
            float H2 = frac(sin(D.w * 39.3468 + s * 11.135 + k * 26.651) * 24634.6345);
            float From = (k == 0 ? (H1 - 0.5) * 0.8 : H1 * 2.0 - 1.0) * 0.85 * Half;
            float3 V = Q - Cut.xyz * From;
            float Down = dot(V, Way);
            float Length = min(St.w, @LONGEST@) * (k == 0 ? 1.0 : lerp(@SHORT@, @LONG@, H2));
            if (Down < -0.3 || Down > Length || Deep > min(2.0 + 0.6 * max(Down, 0.0), 8.0)) continue;
            float Wander = @WANDER@ * (sin(Down * 0.9 + H1 * 6.283) + 0.5 * sin(Down * 2.3 + H2 * 6.283)) * saturate(Down / 1.5);
            float Across = abs(dot(V, Side) - Wander);
            float Wide = k == 0 ? @MAIN@ : lerp(@THIN@, @THICK@, H2);
            Wide *= (1.0 + @LIPWIDE@ * exp(-max(Down, 0.0) / @LIPCM@)) * lerp(1.0, @TIP@, saturate(Down / max(Length, 0.01))) * sqrt(saturate((Length - Down) / 0.8));
            R = max(R, saturate((Wide - Across) / max(Wide * 0.3, 0.02)) * saturate((Down + 0.3) * 4.0));
        }
        Run = max(Run, R);
"""
for token, value in (("@LEAST@", BLOOD_RUNS_MIN), ("@MOST@", BLOOD_RUNS_MAX), ("@PERCM@", BLOOD_RUNS_PER_CM), ("@SHORT@", BLOOD_RUN_LENGTH_MIN),
                     ("@LONG@", BLOOD_RUN_LENGTH_MAX), ("@WANDER@", BLOOD_RUN_WANDER_CM), ("@MAIN@", BLOOD_RUN_MAIN_CM), ("@THIN@", BLOOD_RUN_THIN_CM_MIN),
                     ("@THICK@", BLOOD_RUN_THIN_CM_MAX), ("@LIPWIDE@", BLOOD_RUN_LIP_WIDE), ("@LIPCM@", BLOOD_RUN_LIP_CM), ("@TIP@", BLOOD_RUN_TIP_SHARE), ("@LONGEST@", BLOOD_RUN_LONGEST_CM)):
    RUNS_CODE = RUNS_CODE.replace(token, "%.3f" % value)
shaped, runs_made = re.subn(r"        (?:float Cross = dot\(Cut\.xyz, Side\);|// Runs from the lower lip).*?        Run = max\(Run, R\);\n",
                            lambda m: RUNS_CODE, shaped, count=1, flags=re.S)
if not runs_made:
    unreal.log_error("OUT the blood's runs were not found in its code")
# The smear round a cut dries towards its edge, but a run is fresh blood still running: wet and sharp-lit, not dull.
shaped = shaped.replace("Dry += max(D.y, 0.60 * (1.0 - IsBruise) * saturate(length(Qc) / max(W.w * Brim, 0.01))) * Here;",
                        "Dry += max(D.y, 0.60 * (1.0 - IsBruise) * (Spot >= Run ? 1.0 : 0.0) * saturate(length(Qc) / max(W.w * Brim, 0.01))) * Here;")
if "(Spot >= Run ? 1.0 : 0.0)" not in shaped:
    unreal.log_error("OUT the blood's drying was not found in its code")
shaped = re.sub(r"float Brim = Half > 0\.0 \? [\d.]+ : 1\.0;", "float Brim = Half > 0.0 ? %.3f : 1.0;" % BLOOD_BRIM_SHARE, shaped)
shaper.set_editor_property("code", shaped)
# The blood over a cut's lips is shaped by them: rounded over the swollen edge, falling into the cut.
if not lib.get_material_property_input_node(blood, unreal.MaterialProperty.MP_NORMAL):
    thinner = [e for e in mine if isinstance(e, unreal.MaterialExpressionCustom) and str(e.get_editor_property("code")).startswith("return A * lerp(1.0,")]
    if thinner:
        lib.connect_material_property(lip_normal(blood, 600, 1500, lib.get_inputs_for_material_expression(blood, thinner[0])[1], True, 0.0), "", unreal.MaterialProperty.MP_NORMAL)
for code in mine:
    if isinstance(code, unreal.MaterialExpressionCustom) and "float Hx = ddx(H);" in str(code.get_editor_property("code")):
        code.set_editor_property("code", lip_code(0.0))
lift = lib.get_material_property_input_node(blood, unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
if not lift:
    lift = node(blood, unreal.MaterialExpressionMultiply, 600, 1200)
    link(node(blood, unreal.MaterialExpressionVertexNormalWS, 400, 1200), lift, "A")
    lib.connect_material_property(lift, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
if isinstance(lift, unreal.MaterialExpressionMultiply):
    lift.set_editor_property("const_b", BLOOD_LIFT_CM)
else:
    unreal.log_error("OUT the blood is moved off the skin by something else: %s" % lift.get_name())
lib.recompile_material(blood)
save(blood)

# ---- the models: their materials, and their points kept where the game can read them (a limb cut off is made from them)
for name, slots in (("SK_AnatomyMuscle", {"Muscle": muscle}), ("SK_AnatomyBones", BONE_SLOTS)):
    mesh = unreal.load_asset("%s/%s" % (FOLDER, name))
    worn = []
    for slot in mesh.get_editor_property("materials"):
        called = str(slot.get_editor_property("material_slot_name"))
        mat = slots.get(called)
        if mat:
            slot.set_editor_property("material_interface", mat)
        worn.append(slot)
    mesh.set_editor_property("materials", worn)
    save(mesh)
    unreal.log_warning("OUT %s wears %s" % (name, [m.material_interface.get_name() if m.material_interface else None for m in mesh.materials]))

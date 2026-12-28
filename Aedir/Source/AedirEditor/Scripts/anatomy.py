# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=anatomy.py
# The body's three layers: what a cut does to the skin, and the muscle and bone under it.
# - The game gives every open cut to the materials in a small data texture (Cuts, UAedirWoundComponent): three rows, a texel
#   for each cut: its middle in the bind pose and half its length; the way it runs and half its width; the way off the skin
#   and, in w, how deep it goes and how the muscle gapes: its whole part the depth in hundredths (0: only the skin is cut;
#   1 to 99: cut into the muscle, short of the bone; 100: through the muscle to the bone), its fraction the share of the
#   skin's half width the muscle gapes.
# - M_AedirSkinOpen is the MetaHuman skin with those cuts opened: gone inside a cut (masked away), a narrow cut edge of
#   dermis and fat round its lips. The body's and the face's skins have a copy each on it (<name>_Open), worn only while
#   there is a cut to show. The body's is drawn from inside too, dark: the last thing behind a cut where the muscle has a gap.
#   A cut is ragged, of uneven width and torn on past its ends, the skin round it a little bruised and grazed.
# - M_AedirMuscle is the muscle model under it, drawn only round the cuts with its own picture, the colours carried over to
#   wet muscle's by their brightness, blood on it in patches. A deep cut opens it as well, and the bone model shows; one
#   short of the bone cuts its outer shell away along a groove, and what lies under it shows.
# - M_AedirMuscleCut is the cap over a limb's cut where the muscle model's hollow shells leave it open: the muscle's own
#   picture projected onto it, in wet muscle's colours, blood on it in patches, the skin and fat round its edge.
# - M_AedirBoneCut is a bone's cut end: the bone model's own picture projected onto it, blood on it in patches.
# - M_AedirBone (an instance a bone, MI_AedirBone_<slot>) is the bones, stained with blood; on the body (Masked 1) drawn only
#   where a deep cut is open to them, so they never show through whole skin.
# - The blood on the skin (M_AedirBloodSkin) is thick and dark, gone over an open cut, so the muscle shows.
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
# The cut edge of the skin: a narrow rim (cm wide, from the least to the most along the edge) where the skin's thickness
# shows, the pale dermis and a little yellow fat at the very edge, and how far it covers the skin there.
LIP = unreal.LinearColor(0.45, 0.30, 0.18, 1.0)
# The inside of the skin, seen through a cut where no muscle lies behind it, lit only by the cut's light.
SKIN_INSIDE = unreal.LinearColor(0.16, 0.03, 0.024, 1.0)
LIP_MIN_CM = 0.08
LIP_MAX_CM = 0.16
LIP_MOST = 1.0
# Out from the edge the cut skin is a raw pink-red; the skin rises a little (cm) at the rim's crest, this far out from the
# edge (cm), and falls away this deep (cm) into the opening, rounding it.
LIP_SWOLLEN = unreal.LinearColor(0.32, 0.12, 0.09, 1.0)
LIP_SWELL_CM = 0.05
LIP_CREST_CM = 0.12
LIP_DROP_CM = 0.1
# The skin round a cut, bruised and scraped by the blow: a dark purple red here, a raw grazed pink there, over this far
# from the edge (cm) and at most this much.
RIM_BRUISE = unreal.LinearColor(0.05, 0.009, 0.016, 1.0)
RIM_GRAZE = unreal.LinearColor(0.13, 0.022, 0.017, 1.0)
RIM_CM = 1.4
RIM_MOST = 0.3
# The muscle: the colour of the blood on it, and how far round a cut it is drawn (cm).
MUSCLE_BLOOD = unreal.LinearColor(0.075, 0.003, 0.002, 1.0)
MUSCLE_ROUND_CM = 3.0
# A point of the muscle is under a cut this far out from it across the skin (cm, beyond its half length) and down to this
# deep under it.
MUSCLE_BACK_REACH_CM = 4.0
MUSCLE_BACK_DEEP_CM = 30.0
# The muscle model lies 0.85 cm under the skin all over (measured from the skin straight in: the same on the thigh, the arm, the
# chest, the belly and the calf); under a cut it is pushed out along its normals by MusclePushCm (a material parameter)
# towards the skin's inside, so through the cut it lies just under the skin's edge, less out to MusclePushFallCm past the
# opening and not at all further, where the skin is whole over it and pushed out it would come through.
MUSCLE_PUSH_CM = 0.5
MUSCLE_PUSH_FALL_CM = 1.0
# The muscle's own lips round a deep cut: how wide they are (cm) and how much blood lies on them.
MUSCLE_LIP_CM = 0.3
MUSCLE_LIP_BLOOD = 0.5
# The muscle's inside, seen through a deep cut, lies under the skin and in the body's shadow, lit only by what comes in
# through the opening: no light of its own.
MUSCLE_ABOVE_SKIN_CM = 0.5
# How dark the muscle's inside seen from behind at the bottom of a cut is MUSCLE_DEPTH_DARK_CM under the skin (of its colour).
MUSCLE_DEPTH_DARK = 0.45
MUSCLE_DEPTH_DARK_CM = 4.0
# The bottom of a cut lies in the shade of its walls, where neither the sun nor the sky reaches it straight; what light it has
# comes in through the opening off its wet red walls, lit by the sun and the sky, and through the flesh. It is given as so
# many times the sky light a face open to the sky would take (the muscle's inside seen from behind and the skin's inside
# alike), so it is never black, and as dark as the sky at night. A material parameter (CutBottomSky), this its first value.
CUT_BOTTOM_SKY = 1.5
# The muscle shows its own picture (the model's, Male Full Body Ecorche: fourteen pictures of 1024 put side by side in one,
# T_AnatomyMuscle_A, with their normal maps in T_AnatomyMuscle_N), only its colours carried over to those of wet muscle by
# their brightness, as a gradient map: black to MuscleDark, MuscleMidAt bright (the picture's red fibres) to MuscleMid, white
# (its tendons and sheaths) to MusclePale, MuscleRemap of the way from its own colours. Past MuscleMidAt the way to the pale
# colour rises by the power MusclePaleCurve, so the picture's pink between the fibres stays red and only its brightest
# (its white tendons, about the brightest tenth of the picture) goes pale. The brightness alone picks the colour, so every
# fibre and line of the picture stays. Material parameters, these their first values.
MUSCLE_DARK = unreal.LinearColor(0.03, 0.002, 0.0015, 1.0)
MUSCLE_MID = unreal.LinearColor(0.30, 0.025, 0.018, 1.0)
MUSCLE_PALE = unreal.LinearColor(0.28, 0.085, 0.065, 1.0)
MUSCLE_MID_AT = 0.3
MUSCLE_PALE_CURVE = 2.5
MUSCLE_REMAP = 0.9
# Then graded towards blood: its luminance kept exactly (the picture's lines, darks and lights), its reds pushed towards
# BloodGradeColor by BloodGrade (0 to 1), the more the redder a point already is.
MUSCLE_BLOOD_GRADE = 0.25
MUSCLE_BLOOD_GRADE_COLOR = unreal.LinearColor(0.30, 0.006, 0.005, 1.0)
BLOOD_GRADE_CODE = """
float3 W = float3(0.2126, 0.7152, 0.0722);
float L = dot(C, W);
float3 T = Blood.rgb * (L / max(dot(Blood.rgb, W), 0.0001));
float Red = saturate((C.r - max(C.g, C.b)) / max(C.r, 0.0001) * 2.0);
return lerp(C, saturate(T), saturate(Strength) * Red);
"""
# Blood lies on it only in patches: up to InsideBloodOverlay (from the wound component) where the patches are thickest,
# none where they thin out past MUSCLE_BLOOD_PATCH of the noise; on its lips round a deep cut MUSCLE_LIP_BLOOD of it.
MUSCLE_BLOOD_PATCH = 0.4
# The model came with pieces of a skeleton in it, which have no picture: their UVs fall together on the plain beige square
# at the top left of the picture. They are not drawn: where a cut is open to the bone, the bone model shows. The model's
# other faces without a picture fall on the plain red square beside it and are drawn in its colour, remapped as the rest.
# A cut into the muscle short of the bone opens a groove in it, at the shallowest this share of the length and of the width
# of an opening to the bone (growing to all of them as it goes deeper): the muscle's outer shell is cut away there and what
# lies under it shows.
GROOVE_LONG = 0.55
GROOVE_WIDE = 0.45
# How wet the muscle is (roughness, its own wet sheen and under blood).
MUSCLE_ROUGH = 0.42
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
BLOOD_OVER_CUT = 0.0
BLOOD_FILL_CM = 0.0
BLOOD_THIN_CM = 0.1
BLOOD_BRIM_SHARE = 0.08
# The blood's own film: as thick as BloodFilmCm where it lies full (the game sets it from the wound component), rising
# smoothly from its edges, so a run is rounded at its sides and a pool flat in its middle and both catch the light on that.
# Seen from far enough that a pixel covers BloodFilmFadeNearCm of skin it starts to flatten out, gone at
# BloodFilmFadeFarCm: there its edges would be steps a pixel wide and glitter.
BLOOD_FILM_CM = 0.08
BLOOD_FILM_FADE_NEAR_CM = 0.04
BLOOD_FILM_FADE_FAR_CM = 0.12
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
# Under a deep cut the blood runs as one sheet first (as long as the game says, the fifth data row): as wide as the lower
# lip, rounded off towards the cut's ends, its lower edge in lobes (down to BLOOD_SHEET_LOBE_LEAST of its length between
# them) that run on as the runs, as many more as the game says; those runs are wider by BLOOD_RUN_SHEET_WIDER under a
# sheet three centimetres long.
BLOOD_SHEET_LOBE_LEAST = 0.5
BLOOD_RUN_SHEET_WIDER = 0.5
# However long the blood has run, a run goes no further than this from the cut (it is spread thin and dries on the way).
# The game keeps a stab's or a split's runs shorter (StabRunLongestCm on the wound component).
BLOOD_RUN_LONGEST_CM = 60.0
BLOOD_LIFT_CM = 0.15
# Cross-sections of a severed limb, where the hollow shells of the muscle model leave the cut open: a cap over it showing
# the muscle model's own picture, projected from the three sides (a square of the picture with fibres only, its corner at
# FLESH_PICTURE_AT and FLESH_PICTURE_SIZE across, in the picture's UVs), FLESH_PICTURE_CM across on the cut, carried over
# to wet muscle's colours as the muscle's is (M_AedirMuscle's parameters, the same first values); blood on it in patches,
# up to FLESH_BLOOD_MOST.
FLESH_PICTURE_AT = (0.296875, 0.421875)
FLESH_PICTURE_SIZE = 0.0625
FLESH_PICTURE_CM = 3.0
FLESH_BLOOD_MOST = 0.45
# The rim of a limb's cut face: the skin cut through (its outer share of the rim) and the fat under it, their colours, and
# how rough it and the flesh are.
CUT_SKIN_SHARE = 0.75
CUT_DERMIS = unreal.LinearColor(0.30, 0.12, 0.08, 1.0)
CUT_FAT = unreal.LinearColor(0.42, 0.30, 0.11, 1.0)
CUT_FAT_ROUGH = 0.35
CUT_FLESH_ROUGH = 0.42
# A bone's cut end: the bone model's own picture (the legs' bones'), projected from the three sides BONE_PICTURE_CM across,
# paled as the bones are (BONE_TINT); blood on it in patches, up to BONE_END_BLOOD_MOST.
BONE_PICTURE_CM = 4.0
BONE_END_BLOOD = unreal.LinearColor(0.10, 0.006, 0.004, 1.0)
BONE_END_BLOOD_MOST = 0.4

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
    // The muscle opens shorter than the skin, its edge wavering slowly (no fine notches: on the muscle model's faces they
    // read as spikes). Short of the bone it is a groove, narrower and shorter the shallower it goes.
    float Short = Long * (Depth >= 1.0 ? 0.85 : lerp(@GROOVE_LONG@, 0.85, Depth));
    float V = saturate(Along / Short);
    float Torn = 0.85 + 0.3 * Noise;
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

# How much of the push a point of the muscle takes: 1 under a cut's opening, less out to Fall (cm) past it.
MUSCLE_PUSH_CODE = """
float Most = 0.0;
[loop] for (int i = 0; i < (int)Count; i++)
{
    float4 A = Cuts.Load(int3(i, 0, 0));
    float4 B = Cuts.Load(int3(i, 1, 0));
    float4 N = Cuts.Load(int3(i, 2, 0));
    float3 Q = P - A.xyz;
    float Under = -dot(Q, N.xyz);
    if (Under < -2.0 || Under > 4.0) continue;
    float3 F = Q + N.xyz * Under;
    float Along = dot(F, B.xyz);
    float Across = length(F - B.xyz * Along);
    float Out = max(abs(Along) - max(abs(A.w), 0.01), 0.0) + max(Across - B.w, 0.0);
    Most = max(Most, saturate(1.0 - Out / max(Fall, 0.01)));
}
return Most;
"""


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


# The blood over a cut's lips: their rise (drop 0, flat over the opening) and on it the blood's own film, thickest where
# it lies full (F 1, flat there) and rising from nothing at its edges, faded out as a pixel grows wider than Near to Far.
BLOOD_NORMAL_TEMPLATE = """
float X = -D;
float3 Px = ddx(WP); float3 Py = ddy(WP);
float Pixel = max(length(Px), length(Py));
float Keep = 1.0 - saturate((Pixel - Near) / max(Far - Near, 0.0001));
float Lip = @SWELL@ * smoothstep(-0.05, @CREST@, X) * (1.0 - smoothstep(@CREST@, @CREST@ * 3.0, X));
float H = Lip + Film * Keep * smoothstep(0.0, 1.0, saturate(F));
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


def sky_light(mat, x, y):
    """The sky light from straight above, blurred over the whole sky (what a face open to the sky takes of it)."""
    sample = node(mat, unreal.MaterialExpressionSkyLightEnvMapSample, x, y)
    link(colour(mat, x - 200, y, unreal.LinearColor(0.0, 0.0, 1.0, 1.0)), sample, "Direction")
    link(number(mat, x - 200, y + 100, 1.0), sample, "Roughness")
    return sample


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
red = shape(skin, 2800, 2900, "float3 Round = lerp(Bruise, Graze, saturate((N - 0.55) * 4.0)); float W = %s; return lerp(Round, lerp(Swollen, Lip, saturate(1.0 + D / (W * 0.45))), saturate(1.0 + D / W));" % LIP_WIDTH,
            D=inside, N=wobble, Lip=colour(skin, 2500, 2950, LIP), Swollen=colour(skin, 2500, 3250, LIP_SWOLLEN),
            Bruise=colour(skin, 2500, 3050, RIM_BRUISE), Graze=colour(skin, 2500, 3150, RIM_GRAZE))
red.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
link(shape(skin, 2900, 2800, "return Side < 0.0 ? Inside : Red;", Side=side, Inside=colour(skin, 2700, 2800, SKIN_INSIDE), Red=red), raw, "BaseColor")
# Looking into a cut (aedir.WoundLayerView): the skin's inside drawn plain blue, to tell it from the muscle; otherwise it
# takes its share of the sky light at the bottom of the cut (CUT_BOTTOM_SKY).
skin_view = node(skin, unreal.MaterialExpressionScalarParameter, 2700, 2650, parameter_name="LayerView", default_value=0.0)
skin_viewed = shape(skin, 3000, 2750, "return Side >= 0.0 ? float3(0.0, 0.0, 0.0) : View > 0.5 ? float3(0.0, 0.0, 2.0) * Exposure : Inside * Sky.rgb * Share;",
                    View=skin_view, Side=side, Exposure=node(skin, unreal.MaterialExpressionEyeAdaptationInverse, 2800, 2650),
                    Inside=colour(skin, 2800, 2550, SKIN_INSIDE), Sky=sky_light(skin, 2800, 2450),
                    Share=node(skin, unreal.MaterialExpressionScalarParameter, 2800, 2350, parameter_name="CutBottomSky", default_value=CUT_BOTTOM_SKY))
skin_viewed.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
link(skin_viewed, raw, "EmissiveColor")
link(shape(skin, 2700, 3000, "return D > -0.15 ? 0.35 : 0.5;", D=inside), raw, "Roughness")
link(lip_normal(skin, 2600, 3400, inside, skin.get_editor_property("tangent_space_normal")), raw, "Normal")
# Not the face's: its inside would show behind the eyelids and the lips, and to an eye inside the head.
lined = node(skin, unreal.MaterialExpressionScalarParameter, 2500, 3300, parameter_name="InsideDrawn", default_value=0.0)
# SkinHidden 1 takes the whole skin away, to see the muscle model as it is under it (aedir.HideWoundLayers 4).
skin_hidden = node(skin, unreal.MaterialExpressionScalarParameter, 2500, 3200, parameter_name="SkinHidden", default_value=0.0)
link(shape(skin, 2800, 3100, "return Hidden > 0.5 ? 0.0 : Side < 0.0 && D <= 0.0 && Gone <= 0.0 ? Lined : 0.0;", Side=side, D=inside, Lined=lined, Gone=zone, Hidden=skin_hidden), raw, "OpacityMask")
both = node(skin, unreal.MaterialExpressionBlendMaterialAttributes, 3300, 2600)
link(whole, both, "A")
link(raw, both, "B")
link(shape(skin, 3150, 2700, "return max(max(Cover, Gone), Hidden);", Cover=cover, Gone=zone, Hidden=skin_hidden), both, "Alpha")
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
# The picture's colours carried over to wet muscle's by their brightness (MUSCLE_DARK and on, above); 0 in w where the face
# is one of the skeleton's pieces the model came with (on the plain beige square), not drawn.
REMAP_CODE = """
float2 At = frac(UV);
float L = dot(Pic, float3(0.2126, 0.7152, 0.0722));
float3 Ramp = L < MidAt ? lerp(Dark, Mid, L / max(MidAt, 0.001)) : lerp(Mid, Pale, pow(saturate((L - MidAt) / max(1.0 - MidAt, 0.001)), max(Curve, 0.01)));
return float4(lerp(Pic, Ramp, saturate(Share)), At.x < 0.25 && At.y < 0.25 ? 0.0 : 1.0);
"""
fresh(FOLDER + "/M_AedirMuscle")
muscle = tools.create_asset("M_AedirMuscle", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
muscle.set_editor_property("blend_mode", unreal.BlendMode.BLEND_MASKED)
muscle.set_editor_property("two_sided", True)
inside, noise, deep = cuts(muscle, -800, 400, None, False)
side = node(muscle, unreal.MaterialExpressionTwoSidedSign, -600, 900)
groove = MADE[muscle.get_name()][2]
# 1 at the edge of an opening or a groove in the muscle, 0 away from it.
lip = shape(muscle, -600, 250, "return Side < 0.0 ? 0.0 : saturate(1.0 + max(Deep, Groove) / %.3f);" % MUSCLE_LIP_CM, Deep=deep, Groove=groove, Side=side)
drawn_picture = node(muscle, unreal.MaterialExpressionTextureSample, -1300, -300, texture=unreal.load_asset(FOLDER + "/T_AnatomyMuscle_A"))
remapped = shape(muscle, -1100, -300, REMAP_CODE, Pic=drawn_picture, UV=node(muscle, unreal.MaterialExpressionTextureCoordinate, -1300, -150, coordinate_index=0),
                 Dark=node(muscle, unreal.MaterialExpressionVectorParameter, -1300, -650, parameter_name="MuscleDark", default_value=MUSCLE_DARK),
                 Mid=node(muscle, unreal.MaterialExpressionVectorParameter, -1300, -550, parameter_name="MuscleMid", default_value=MUSCLE_MID),
                 Pale=node(muscle, unreal.MaterialExpressionVectorParameter, -1300, -450, parameter_name="MusclePale", default_value=MUSCLE_PALE),
                 MidAt=node(muscle, unreal.MaterialExpressionScalarParameter, -1300, -750, parameter_name="MuscleMidAt", default_value=MUSCLE_MID_AT),
                 Curve=node(muscle, unreal.MaterialExpressionScalarParameter, -1300, -950, parameter_name="MusclePaleCurve", default_value=MUSCLE_PALE_CURVE),
                 Share=node(muscle, unreal.MaterialExpressionScalarParameter, -1300, -850, parameter_name="MuscleRemap", default_value=MUSCLE_REMAP))
remapped.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
meat = node(muscle, unreal.MaterialExpressionComponentMask, -900, -300, r=True, g=True, b=True, a=False)
link(remapped, meat, "")
meat = shape(muscle, -700, -450, BLOOD_GRADE_CODE, C=meat,
             Blood=node(muscle, unreal.MaterialExpressionVectorParameter, -900, -600, parameter_name="BloodGradeColor", default_value=MUSCLE_BLOOD_GRADE_COLOR),
             Strength=node(muscle, unreal.MaterialExpressionScalarParameter, -900, -700, parameter_name="BloodGrade", default_value=MUSCLE_BLOOD_GRADE))
meat.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
pictured = node(muscle, unreal.MaterialExpressionComponentMask, -900, -200, r=False, g=False, b=False, a=True)
link(remapped, pictured, "")
bumps = node(muscle, unreal.MaterialExpressionTextureSample, -900, 0, texture=unreal.load_asset(FOLDER + "/T_AnatomyMuscle_N"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
# Blood on it in patches only, up to InsideBloodOverlay; on the lips of a deep cut MUSCLE_LIP_BLOOD.
overlay = node(muscle, unreal.MaterialExpressionScalarParameter, -650, -100, parameter_name="InsideBloodOverlay", default_value=0.45)
wet = shape(muscle, -450, 0, "return max(Overlay * saturate((Noise - %.3f) / %.3f), Lip * %.3f);" % (MUSCLE_BLOOD_PATCH, 1.0 - MUSCLE_BLOOD_PATCH, MUSCLE_LIP_BLOOD),
            Noise=noise, Lip=lip, Overlay=overlay)
bloody = node(muscle, unreal.MaterialExpressionLinearInterpolate, -250, -300)
link(meat, bloody, "A")
link(colour(muscle, -450, -200, MUSCLE_BLOOD), bloody, "B")
link(wet, bloody, "Alpha")
view_dark = node(muscle, unreal.MaterialExpressionScalarParameter, -250, -450, parameter_name="LayerView", default_value=0.0)
under = shape(muscle, -150, -700, MUSCLE_UNDER_CODE.replace("@DEEP@", "%.2f" % MUSCLE_BACK_DEEP_CM).replace("@REACH@", "%.2f" % MUSCLE_BACK_REACH_CM),
              P=inside_at(muscle), Cuts=cuts_data(muscle), Count=node(muscle, unreal.MaterialExpressionScalarParameter, -350, -700, parameter_name="CutCount", default_value=0.0))
# The muscle's faces seen from behind, at the bottom of a cut (below), the deeper under the skin the darker its colour, to
# MUSCLE_DEPTH_DARK of it MUSCLE_DEPTH_DARK_CM down.
seen_colour = shape(muscle, -50, -350, "return View > 0.5 ? float3(0.0, 0.0, 0.0) : Colour * (Side < 0.0 ? lerp(1.0, %.3f, saturate(Under / %.2f)) : 1.0);"
                    % (MUSCLE_DEPTH_DARK, MUSCLE_DEPTH_DARK_CM), View=view_dark, Colour=bloody, Side=side, Under=under)
seen_colour.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(seen_colour, "", unreal.MaterialProperty.MP_BASE_COLOR)
# Looking into a cut (aedir.WoundLayerView): 1 draws the faces seen from the front green and from behind red; 2 draws how
# deep under the skin at the cut each point lies, in bands: cyan to 0.5 cm, green to 1, yellow to 2, orange to 4, red past
# that, grey away from every cut; otherwise its inside seen from behind at the bottom of a cut takes its share of the sky
# light (CUT_BOTTOM_SKY), the rest none.
view = node(muscle, unreal.MaterialExpressionScalarParameter, 50, -850, parameter_name="LayerView", default_value=0.0)
LAYER_VIEW_CODE = """
if (View < 0.5) return Side < 0.0 ? Colour * Sky.rgb * Share : float3(0.0, 0.0, 0.0);
if (View < 1.5) return (Side < 0.0 ? float3(2.0, 0.0, 0.0) : float3(0.0, 2.0, 0.0)) * Exposure;
float3 Band = Under < -0.5 ? float3(0.3, 0.3, 0.3) : Under < 0.5 ? float3(0.0, 2.0, 2.0) : Under < 1.0 ? float3(0.0, 2.0, 0.0) : Under < 2.0 ? float3(2.0, 2.0, 0.0) : Under < 4.0 ? float3(2.0, 0.7, 0.0) : float3(2.0, 0.0, 0.0);
return Band * Exposure;
"""
viewed = shape(muscle, 450, -550, LAYER_VIEW_CODE, View=view, Side=side, Under=under, Colour=seen_colour, Sky=sky_light(muscle, 250, -1000),
               Share=node(muscle, unreal.MaterialExpressionScalarParameter, 250, -1100, parameter_name="CutBottomSky", default_value=CUT_BOTTOM_SKY), Exposure=node(muscle, unreal.MaterialExpressionEyeAdaptationInverse, 250, -850))
viewed.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(viewed, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
# Its own normal maps.
lib.connect_material_property(bumps, "RGB", unreal.MaterialProperty.MP_NORMAL)
lib.connect_material_property(shape(muscle, -250, 100, "return lerp(%.3f, %.3f, W);" % (MUSCLE_ROUGH, MUSCLE_ROUGH_WET), W=wet), "", unreal.MaterialProperty.MP_ROUGHNESS)
# Open where a deep cut is, and cut away along a groove. Its faces seen from the front are drawn; from behind, a face shows a
# shell's inside, drawn only round a cut (within MUSCLE_ROUND_CM), where it is the muscle the cut goes into: the shells are
# hollow, and through an opening in one the body's skin from inside would show, black in the shade of the body, where in a
# body the muscle goes on. Its own picture on it, darker the deeper it lies (above).
# Where the muscle model stands out past the skin (on the face it is not fitted to it), it is not drawn, inside or out: it
# would stand in front of the skin round a cut as a sheet. Above the skin at the cut by more than MUSCLE_ABOVE_SKIN_CM is out.
drawn = shape(muscle, -250, 450, "return Pictured > 0.5 && Under > -%.2f && D > -%.2f && (Side < 0.0 || (Deep <= 0.0 && Groove <= 0.0)) ? 1.0 : 0.0;"
              % (MUSCLE_ABOVE_SKIN_CM, MUSCLE_ROUND_CM), D=inside, Deep=deep, Groove=groove, Side=side, Under=under, Pictured=pictured)
# Pushed out towards the skin (MUSCLE_PUSH_CM, above).
push = node(muscle, unreal.MaterialExpressionScalarParameter, 100, 700, parameter_name="MusclePushCm", default_value=MUSCLE_PUSH_CM)
# Read in the vertex shader, from the bind pose straight (not through the interpolators the pixels read).
push_share = shape(muscle, 100, 800, MUSCLE_PUSH_CODE, P=node(muscle, unreal.MaterialExpressionPreSkinnedPosition, -100, 800), Cuts=cuts_data(muscle),
                   Count=node(muscle, unreal.MaterialExpressionScalarParameter, -100, 900, parameter_name="CutCount", default_value=0.0),
                   Fall=node(muscle, unreal.MaterialExpressionScalarParameter, -100, 1000, parameter_name="MusclePushFallCm", default_value=MUSCLE_PUSH_FALL_CM))
push_by = node(muscle, unreal.MaterialExpressionMultiply, 250, 750)
link(push, push_by, "A")
link(push_share, push_by, "B")
pushed = node(muscle, unreal.MaterialExpressionMultiply, 300, 650)
link(node(muscle, unreal.MaterialExpressionVertexNormalWS, 100, 600), pushed, "A")
link(push_by, pushed, "B")
lib.connect_material_property(pushed, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
# WholeShown 1 draws all of it seen from the front (with the skin taken away, aedir.HideWoundLayers 4: the muscle model as it is).
whole_shown = node(muscle, unreal.MaterialExpressionScalarParameter, -250, 550, parameter_name="WholeShown", default_value=0.0)
lib.connect_material_property(shape(muscle, -50, 450, "return Whole > 0.5 ? (Side > 0.0 ? Pictured : 0.0) : Drawn;", Whole=whole_shown, Drawn=drawn, Pictured=pictured, Side=side), "", unreal.MaterialProperty.MP_OPACITY_MASK)
lib.set_material_usage(muscle, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
lib.recompile_material(muscle)
save(muscle)

# ---- flesh cut across: the muscle model's own picture projected onto the cut from the three sides, in wet muscle's colours,
# blood on it in patches; round its edge (the vertex colour's red, 1 at the skin's cut edge, 0 inside the rim) the skin cut
# through and the fat under it.
# The point's UV in the picture seen from each of the three sides, and how much each side counts (by the way the face looks).
TRIPLANAR_CODE = """
float3 W = pow(abs(N), 4.0); W /= max(W.x + W.y + W.z, 0.0001);
float2 X = At + frac(P.yz / Cm) * Size; float2 Y = At + frac(P.xz / Cm) * Size; float2 Z = At + frac(P.xy / Cm) * Size;
return Pic.SampleGrad(PicSampler, X, ddx(P.yz / Cm) * Size, ddy(P.yz / Cm) * Size).rgb * W.x
     + Pic.SampleGrad(PicSampler, Y, ddx(P.xz / Cm) * Size, ddy(P.xz / Cm) * Size).rgb * W.y
     + Pic.SampleGrad(PicSampler, Z, ddx(P.xy / Cm) * Size, ddy(P.xy / Cm) * Size).rgb * W.z;
"""


def triplanar(mat, x, y, texture, at, size, cm):
    picture = node(mat, unreal.MaterialExpressionTextureObject, x - 300, y, texture=texture)
    seen = shape(mat, x, y, TRIPLANAR_CODE, P=node(mat, unreal.MaterialExpressionLocalPosition, x - 300, y + 100),
                 N=node(mat, unreal.MaterialExpressionVertexNormalWS, x - 300, y + 200), Pic=picture,
                 At=node(mat, unreal.MaterialExpressionConstant2Vector, x - 300, y + 300, r=at[0], g=at[1]),
                 Size=number(mat, x - 300, y + 400, size), Cm=number(mat, x - 300, y + 500, cm))
    seen.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    return seen


fresh(FOLDER + "/M_AedirMuscleCut")
flesh = tools.create_asset("M_AedirMuscleCut", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
flesh.set_editor_property("two_sided", True)
rim = node(flesh, unreal.MaterialExpressionComponentMask, -700, 150, r=True, g=False, b=False, a=False)
link(node(flesh, unreal.MaterialExpressionVertexColor, -900, 150), rim, "")
cut_picture = triplanar(flesh, -900, -400, unreal.load_asset(FOLDER + "/T_AnatomyMuscle_A"), FLESH_PICTURE_AT, FLESH_PICTURE_SIZE, FLESH_PICTURE_CM)
cut_meat = shape(flesh, -600, -400, REMAP_CODE.replace("float2 At = frac(UV);\n", "").replace("At.x < 0.25 && At.y < 0.25 ? 0.0 : 1.0", "1.0"), Pic=cut_picture,
                 Dark=node(flesh, unreal.MaterialExpressionVectorParameter, -900, -750, parameter_name="MuscleDark", default_value=MUSCLE_DARK),
                 Mid=node(flesh, unreal.MaterialExpressionVectorParameter, -900, -650, parameter_name="MuscleMid", default_value=MUSCLE_MID),
                 Pale=node(flesh, unreal.MaterialExpressionVectorParameter, -900, -550, parameter_name="MusclePale", default_value=MUSCLE_PALE),
                 MidAt=node(flesh, unreal.MaterialExpressionScalarParameter, -900, -850, parameter_name="MuscleMidAt", default_value=MUSCLE_MID_AT),
                 Curve=node(flesh, unreal.MaterialExpressionScalarParameter, -900, -1050, parameter_name="MusclePaleCurve", default_value=MUSCLE_PALE_CURVE),
                 Share=node(flesh, unreal.MaterialExpressionScalarParameter, -900, -950, parameter_name="MuscleRemap", default_value=MUSCLE_REMAP))
cut_meat.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT4)
cut_rgb = node(flesh, unreal.MaterialExpressionComponentMask, -400, -400, r=True, g=True, b=True, a=False)
link(cut_meat, cut_rgb, "")
cut_rgb = shape(flesh, -300, -550, BLOOD_GRADE_CODE, C=cut_rgb,
                Blood=node(flesh, unreal.MaterialExpressionVectorParameter, -500, -700, parameter_name="BloodGradeColor", default_value=MUSCLE_BLOOD_GRADE_COLOR),
                Strength=node(flesh, unreal.MaterialExpressionScalarParameter, -500, -800, parameter_name="BloodGrade", default_value=MUSCLE_BLOOD_GRADE))
cut_rgb.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
# Blood in patches over it, from a noise over the cut.
cut_noise = node(flesh, unreal.MaterialExpressionNoise, -600, -150, scale=0.6, levels=3, output_min=0.0, output_max=1.0)
link(node(flesh, unreal.MaterialExpressionLocalPosition, -800, -150), cut_noise, "")
cut_bloody = shape(flesh, -200, -300, "float3 F = lerp(Meat, Blood, %.3f * saturate((Noise - 0.4) / 0.6)); float3 Edge = Rim > %.3f ? Dermis : Fat; return lerp(F, Edge, smoothstep(0.12, 0.3, Rim));"
                   % (FLESH_BLOOD_MOST, CUT_SKIN_SHARE), Meat=cut_rgb, Blood=colour(flesh, -400, -250, MUSCLE_BLOOD), Noise=cut_noise, Rim=rim,
                   Dermis=colour(flesh, -400, -150, CUT_DERMIS), Fat=colour(flesh, -400, -50, CUT_FAT))
cut_bloody.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(cut_bloody, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(shape(flesh, -400, 250, "return lerp(%.3f, %.3f, smoothstep(0.12, 0.3, Rim));" % (CUT_FLESH_ROUGH, CUT_FAT_ROUGH), Rim=rim), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(flesh)
save(flesh)

# ---- the walls of an open cut (UAedirWoundComponent, aedir.CutWall): the same flesh, the skin and fat round its top (by
# the vertex colour's red), drawn on a ring the game lays round each cut in the bind pose. Each corner is moved out onto
# the cut's own ragged edge as the skin's material finds it (its first UV the cut's slot and whether it follows the skin's
# edge, 0, or the muscle's opening, 1; its second how far under the cut's middle the skin lies there; its third and fourth
# where it lies in the bind pose, the wall itself being told in its bone's frame, with the way from the one frame to the
# other in BindToBoneX, Y and Z), WALL_OUT_CM past it, so the wall stands where the skin and the muscle were cut and
# nowhere else.
WALL_OUT_CM = 0.04
WALL_STEPS = 10
WALL_CODE = """
int Slot = (int)(Which.x + 0.5);
float4 CA = Cuts.Load(int3(Slot, 0, 0));
float4 CN = Cuts.Load(int3(Slot, 2, 0));
float3 Center = CA.xyz;
float3 Q0 = At - Center;
float3 Flat = Q0 - CN.xyz * dot(Q0, CN.xyz);
float R0 = length(Flat);
if (R0 < 0.0001) return float3(0.0, 0.0, 0.0);
float3 Dir = Flat / R0;
float R = R0;
bool OnMuscle = Which.y > 0.5;
[loop] for (int k = 0; k < @STEPS@; k++)
{
    float Out0 = clamp(R - R0, -R0, R0 * 1.5 + 1.0);
    float Sag = Sags.x + Sags.y * Out0 + Bend * Out0 * Out0;
    float3 P = Center + Dir * R - CN.xyz * Sag;
    float3 Facing = CN.xyz;
@BODY@
    float Edge = OnMuscle && max(Deep, Groove) > -50.0 ? max(Deep, Groove) : Best;
    R = clamp(R + 0.8 * Edge, 0.02, R0 * 2.5 + 1.0);
}
float OutR = clamp(R + @OUT@ - R0, -R0, R0 * 1.5 + 1.0);
float3 O = Dir * OutR - CN.xyz * (Sags.y * OutR + Bend * OutR * OutR);
return O.x * ToX.xyz + O.y * ToY.xyz + O.z * ToZ.xyz;
"""
cut_body = CUT_CODE.replace("return float4(Best, Noise, Deep, Groove);", "")
fresh(FOLDER + "/M_AedirCutWall")
wall = assets.duplicate_asset(FOLDER + "/M_AedirMuscleCut", FOLDER + "/M_AedirCutWall")
bind_at = node(wall, unreal.MaterialExpressionAppendVector, -800, 600)
link(node(wall, unreal.MaterialExpressionTextureCoordinate, -1000, 550, coordinate_index=2), bind_at, "A")
bind_z = node(wall, unreal.MaterialExpressionComponentMask, -900, 650, r=True, g=False, b=False, a=False)
link(node(wall, unreal.MaterialExpressionTextureCoordinate, -1000, 650, coordinate_index=3), bind_z, "")
link(bind_z, bind_at, "B")
# The skin's fall's second step per cm out (the fourth UV's second).
bend = node(wall, unreal.MaterialExpressionComponentMask, -900, 750, r=False, g=True, b=False, a=False)
link(node(wall, unreal.MaterialExpressionTextureCoordinate, -1000, 750, coordinate_index=3), bend, "")
wall_snap = shape(wall, -400, 700, WALL_CODE.replace("@BODY@", cut_body).replace("@STEPS@", str(WALL_STEPS)).replace("@OUT@", "%.3f" % WALL_OUT_CM),
                  At=bind_at,
                  ToX=node(wall, unreal.MaterialExpressionVectorParameter, -700, 1100, parameter_name="BindToBoneX", default_value=unreal.LinearColor(1, 0, 0, 0)),
                  ToY=node(wall, unreal.MaterialExpressionVectorParameter, -700, 1200, parameter_name="BindToBoneY", default_value=unreal.LinearColor(0, 1, 0, 0)),
                  ToZ=node(wall, unreal.MaterialExpressionVectorParameter, -700, 1300, parameter_name="BindToBoneZ", default_value=unreal.LinearColor(0, 0, 1, 0)),
                  Cuts=node(wall, unreal.MaterialExpressionTextureObjectParameter, -700, 700, parameter_name="Cuts", texture=blank_cuts()),
                  Count=node(wall, unreal.MaterialExpressionScalarParameter, -700, 800, parameter_name="CutCount", default_value=0.0),
                  Which=node(wall, unreal.MaterialExpressionTextureCoordinate, -700, 900, coordinate_index=0),
                  Sags=node(wall, unreal.MaterialExpressionTextureCoordinate, -700, 1000, coordinate_index=1),
                  Bend=bend)
wall_snap.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
wall_world = node(wall, unreal.MaterialExpressionTransform, -100, 700,
                  transform_source_type=unreal.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                  transform_type=unreal.MaterialVectorCoordTransform.TRANSFORM_WORLD)
link(wall_snap, wall_world, "")
lib.connect_material_property(wall_world, "", unreal.MaterialProperty.MP_WORLD_POSITION_OFFSET)
lib.recompile_material(wall)
save(wall)

# ---- a bone's cut end: the bone model's own picture projected from the three sides, paled as the bones are, blood on it in
# patches
fresh(FOLDER + "/M_AedirBoneCut")
bone = tools.create_asset("M_AedirBoneCut", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
bone.set_editor_property("two_sided", True)
legs = unreal.load_asset("/Game/Characters/MaleSkeleton/Materials/HipsLegs")
leg_picture = None
if isinstance(legs, unreal.MaterialInstance):
    for t in legs.get_editor_property("texture_parameter_values"):
        if str(t.parameter_info.name) == "DiffuseColorMap" and t.parameter_value:
            leg_picture = t.parameter_value
if not leg_picture:
    unreal.log_error("OUT the legs' bones have no picture to put on a bone's cut end")
end_picture = triplanar(bone, -900, 0, leg_picture, (0.0, 0.0), 1.0, BONE_PICTURE_CM)
end_noise = node(bone, unreal.MaterialExpressionNoise, -650, 300, scale=0.6, levels=3, output_min=0.0, output_max=1.0)
link(node(bone, unreal.MaterialExpressionLocalPosition, -850, 300), end_noise, "")
end_seen = shape(bone, -350, 0, "return lerp(Pic * Tint, Blood, %.3f * saturate((Noise - 0.4) / 0.6));" % BONE_END_BLOOD_MOST,
                 Pic=end_picture, Tint=colour(bone, -650, 150, BONE_TINT), Blood=colour(bone, -650, 400, BONE_END_BLOOD), Noise=end_noise)
end_seen.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(end_seen, "", unreal.MaterialProperty.MP_BASE_COLOR)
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
        float4 Sh = Data.Load(int3(i, 8, 0));
        int Runs = (int)clamp(floor(@LEAST@ + Half * @PERCM@), @LEAST@, @MOST@) + (int)Sh.y;
        float R = 0;
        // Under a deep cut a sheet as wide as the lower lip, its lower edge in lobes that run on as the runs.
        float Cross = dot(Cut.xyz, Side);
        float SheetCm = min(Sh.x, St.w);
        if (SheetCm > 0.05 && abs(Cross) > 0.3 && Half > 0.0 && Deep < 2.0)
        {
            float T = dot(Q, Side) / Cross;
            float U = T / Half;
            float Down0 = dot(Q - Cut.xyz * T, Way);
            float Lobes = 0.5 + 0.5 * cos(U * 3.1416 * (float)Runs + D.w * 1.7 + s * 2.3);
            float Edge = SheetCm * sqrt(saturate(1.0 - U * U)) * lerp(@LOBE@, 1.0, Lobes);
            if (abs(U) < 1.0) R = max(R, saturate((Edge - Down0) / 0.25) * saturate((Down0 + 0.3) * 4.0) * saturate(Edge * 4.0));
        }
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
            Wide *= (1.0 + @SHEETWIDER@ * saturate(Sh.x / 3.0)) * (1.0 + @LIPWIDE@ * exp(-max(Down, 0.0) / @LIPCM@)) * lerp(1.0, @TIP@, saturate(Down / max(Length, 0.01))) * sqrt(saturate((Length - Down) / 0.8));
            R = max(R, saturate((Wide - Across) / max(Wide * 0.3, 0.02)) * saturate((Down + 0.3) * 4.0));
        }
        RunDry = R > Run ? StDry : RunDry;
        Run = max(Run, R);
"""
for token, value in (("@LEAST@", BLOOD_RUNS_MIN), ("@MOST@", BLOOD_RUNS_MAX), ("@PERCM@", BLOOD_RUNS_PER_CM), ("@SHORT@", BLOOD_RUN_LENGTH_MIN),
                     ("@LONG@", BLOOD_RUN_LENGTH_MAX), ("@WANDER@", BLOOD_RUN_WANDER_CM), ("@MAIN@", BLOOD_RUN_MAIN_CM), ("@THIN@", BLOOD_RUN_THIN_CM_MIN),
                     ("@THICK@", BLOOD_RUN_THIN_CM_MAX), ("@LIPWIDE@", BLOOD_RUN_LIP_WIDE), ("@LIPCM@", BLOOD_RUN_LIP_CM), ("@TIP@", BLOOD_RUN_TIP_SHARE), ("@LONGEST@", BLOOD_RUN_LONGEST_CM),
                     ("@LOBE@", BLOOD_SHEET_LOBE_LEAST), ("@SHEETWIDER@", BLOOD_RUN_SHEET_WIDER)):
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
# Each stream dries on its own once no fresh blood runs down it, the one still fed wet: the game tells how dry it is in its
# way's length (1 wet, 2 dried), and the run's pixels take the dryness of the stream drawn there.
if "float StDry" not in shaped:
    for old, new in (("        float3 Way = St.xyz;\n", "        float Long = length(St.xyz);\n        float3 Way = St.xyz / max(Long, 0.0001);\n        float StDry = saturate(Long - 1.0);\n"),
                     ("    float Run = 0;\n", "    float Run = 0;\n    float RunDry = 0;\n"),
                     ("Dry += max(D.y, 0.60 * (1.0 - IsBruise) * (Spot >= Run ? 1.0 : 0.0) *", "Dry += max(max(D.y, Spot >= Run ? 0.0 : RunDry), 0.60 * (1.0 - IsBruise) * (Spot >= Run ? 1.0 : 0.0) *")):
        if shaped.count(old) != 1:
            unreal.log_error("OUT the blood's code has no %s" % old.strip())
        shaped = shaped.replace(old, new)
shaper.set_editor_property("code", shaped)
# The blood over a cut's lips is shaped by them: rounded over the swollen edge, falling into the cut.
if not lib.get_material_property_input_node(blood, unreal.MaterialProperty.MP_NORMAL):
    thinner = [e for e in mine if isinstance(e, unreal.MaterialExpressionCustom) and str(e.get_editor_property("code")).startswith("return A * lerp(1.0,")]
    if thinner:
        lib.connect_material_property(lip_normal(blood, 600, 1500, lib.get_inputs_for_material_expression(blood, thinner[0])[1], True, 0.0), "", unreal.MaterialProperty.MP_NORMAL)
# The blood's own film on the lips' rise: the code that turns the rise into the way the surface faces is made again with the
# film's pins (how full the blood lies, not counting bruises, and the film's parameters), and the one before it taken out.
def blood_parameter(name, x, y, value):
    for e in unreal.ObjectIterator(unreal.MaterialExpressionScalarParameter):
        if e.get_typed_outer(unreal.Material) == blood and str(e.get_editor_property("parameter_name")) == name:
            e.set_editor_property("default_value", value)
            return e
    return node(blood, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


rises = [e for e in unreal.ObjectIterator(unreal.MaterialExpressionCustom)
         if e.get_typed_outer(unreal.Material) == blood and "float Hx = ddx(H);" in str(e.get_editor_property("code"))]
facing_out = lib.get_material_property_input_node(blood, unreal.MaterialProperty.MP_NORMAL)
if rises and facing_out:
    old = rises[0]
    pins = lib.get_inputs_for_material_expression(blood, old)
    full = [e for e in unreal.ObjectIterator(unreal.MaterialExpressionCustom)
            if e.get_typed_outer(unreal.Material) == blood and str(e.get_editor_property("code")).startswith("// How full the blood lies")]
    for e in full:
        lib.delete_material_expression(blood, e)
    film_full = shape(blood, 300, 1700, "// How full the blood lies, its bruises not counted.\nreturn saturate(M.x) * (1.0 - saturate(M.z));", M=shaper)
    film = shape(blood, 450, 1500, BLOOD_NORMAL_TEMPLATE.replace("@SWELL@", "%.3f" % LIP_SWELL_CM).replace("@CREST@", "%.3f" % LIP_CREST_CM),
                 D=pins[0], WP=pins[1], VN=pins[2], F=film_full,
                 Film=blood_parameter("BloodFilmCm", 250, 1800, BLOOD_FILM_CM),
                 Near=blood_parameter("BloodFilmFadeNearCm", 250, 1900, BLOOD_FILM_FADE_NEAR_CM),
                 Far=blood_parameter("BloodFilmFadeFarCm", 250, 2000, BLOOD_FILM_FADE_FAR_CM))
    film.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
    link(film, facing_out, "")
    for e in rises:
        lib.delete_material_expression(blood, e)
else:
    unreal.log_error("OUT the blood's normal was not found")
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

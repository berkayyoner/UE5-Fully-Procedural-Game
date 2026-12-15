# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=anatomy.py
# The body's three layers: what a cut does to the skin, and the muscle and bone under it.
# - The game gives every open cut to the materials in a small data texture (Cuts, UAedirWoundComponent): three rows, a texel
#   for each cut: its middle in the bind pose and half its length; the way it runs and half its width; the way off the skin
#   and how deep it goes (0: only the skin is cut; above 0, up to 1: the muscle is cut to the bone too, and gapes this share
#   of the skin's half width).
# - M_AedirSkinOpen is the MetaHuman skin with those cuts opened: gone inside a cut, raw red round its lips. The body's and
#   the face's skins have a copy each on it (<name>_Open), worn only while there is a cut to show. The body's is drawn from
#   inside too, dark: the last thing behind a cut where the muscle has a gap.
# - M_AedirMuscle is the muscle under it, drawn only round the cuts, dark under the lips and wet with blood. A deep cut opens
#   it as well, and the bone shows. Behind any cut lies the dark inside of the muscle on the body's far side.
# - M_AedirMuscleCut is the flesh of a limb cut across: bundles of muscle with the pale skin between them.
# - M_AedirBoneCut is a bone's cut end: dense bone round a spongy middle.
# - The blood on the skin (M_AedirBloodSkin) is thin over an open cut, so the muscle shows.
# On a piece cut off the bind pose (place and facing) is in the second to fourth UV instead, round the point PieceAt, with
# OnPiece 1.
import unreal

FOLDER = "/Game/Aedir/Characters/Anatomy"
SKINS = ["/Game/Aedir/Characters/MetaHuman/Build/MHC_AedirMan/Body/Materials/MI_Body_Baked_VT",
         "/Game/Aedir/Characters/MetaHuman/Build/MHC_AedirMan/Face/Materials/MI_Face_Skin_Baked_LOD3_VT"]
# The raw lips of a cut: their colour, how wide they are (cm) and how far they cover the skin at the edge.
LIP = unreal.LinearColor(0.16, 0.008, 0.006, 1.0)
LIP_CM = 0.25
LIP_MOST = 0.45
# The inside of the skin, seen through a cut where no muscle lies behind it.
SKIN_INSIDE = unreal.LinearColor(0.035, 0.003, 0.002, 1.0)
# The muscle: how bright against its picture, how much blood lies on it, and how far round a cut it is drawn (cm).
MUSCLE_TINT = unreal.LinearColor(0.55, 0.42, 0.40, 1.0)
MUSCLE_BLOOD = unreal.LinearColor(0.20, 0.004, 0.003, 1.0)
MUSCLE_BLOOD_SHARE = 0.45
MUSCLE_ROUND_CM = 3.0
# The muscle's own lips round a deep cut: how wide they are (cm), how much blood lies on them and how bright they are. And how
# bright the inside of the muscle is, seen through the cut.
MUSCLE_LIP_CM = 0.3
MUSCLE_LIP_BLOOD = 0.85
MUSCLE_LIP_SHADE = 0.4
MUSCLE_INSIDE_SHADE = 0.25
# How much of the blood on the skin is left over an open cut.
BLOOD_OVER_CUT = 0.15

lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

# How far inside the nearest cut a point is, in cm (below 0 outside, how far off it); the wobble of its edge; and how far
# inside the nearest opening in the muscle.
CUT_CODE = """
float Best = -100.0;
float Deep = -100.0;
float3 C = P * 2.3; float3 F = frac(C); float3 I = floor(C); F = F * F * (3.0 - 2.0 * F);
float4 Ka = frac(sin(float4(dot(I, float3(127.1, 311.7, 74.7)), dot(I + float3(1,0,0), float3(127.1, 311.7, 74.7)), dot(I + float3(0,1,0), float3(127.1, 311.7, 74.7)), dot(I + float3(1,1,0), float3(127.1, 311.7, 74.7)))) * 43758.5453);
float4 Kb = frac(sin(float4(dot(I + float3(0,0,1), float3(127.1, 311.7, 74.7)), dot(I + float3(1,0,1), float3(127.1, 311.7, 74.7)), dot(I + float3(0,1,1), float3(127.1, 311.7, 74.7)), dot(I + float3(1,1,1), float3(127.1, 311.7, 74.7)))) * 43758.5453);
float Noise = lerp(lerp(lerp(Ka.x, Ka.y, F.x), lerp(Ka.z, Ka.w, F.x), F.y), lerp(lerp(Kb.x, Kb.y, F.x), lerp(Kb.z, Kb.w, F.x), F.y), F.z);
[loop] for (int i = 0; i < (int)Count; i++)
{
    float4 A = Cuts.Load(int3(i, 0, 0));
    float3 Q = P - A.xyz;
    float Reach = A.w + 4.0;
    if (dot(Q, Q) > Reach * Reach) continue;
    float4 B = Cuts.Load(int3(i, 1, 0));
    float4 N = Cuts.Load(int3(i, 2, 0));
    float Out = dot(Q, N.xyz);
    if (abs(Out) > 1.5 + A.w * 0.6) continue;
    // The other side of a hand or an ear is as near, and faces away.
    if (dot(Facing, N.xyz) < 0.0) continue;
    float Along = abs(dot(Q, B.xyz));
    float Across = abs(dot(Q, cross(N.xyz, B.xyz)));
    float Wide = B.w * sqrt(saturate(1.0 - Along * Along / max(A.w * A.w, 0.0001))) * (0.9 + 0.2 * Noise);
    Best = max(Best, Along < A.w ? Wide - Across : -length(float2(Along - A.w, Across)));
    float Share = saturate(N.w);
    if (Share <= 0.0) continue;
    // The muscle tears more than the skin: a shorter opening, its edge more ragged and notched along the fibres.
    float Long = max(A.w * 0.85, 0.01);
    float Torn = 0.82 + 0.36 * Noise;
    float Gape = B.w * Share * sqrt(saturate(1.0 - Along * Along / (Long * Long))) * Torn;
    Deep = max(Deep, Along < Long ? Gape - Across : -length(float2(Along - Long, Across)));
}
return float3(Best, Noise, Deep);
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
    code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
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
    return inside, noise, deep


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
inside, _, _ = cuts(skin, 2600, 2600)
side = node(skin, unreal.MaterialExpressionTwoSidedSign, 2500, 3200)
cover = shape(skin, 3000, 2600, "return D > 0.0 || Side < 0.0 ? 1.0 : saturate(1.0 + D / %.3f) * %.3f;" % (LIP_CM, LIP_MOST), D=inside, Side=side)
raw = node(skin, unreal.MaterialExpressionMakeMaterialAttributes, 3000, 2850)
red = shape(skin, 2800, 2900, "return Side < 0.0 ? Inside : Lip;", Side=side, Inside=colour(skin, 2500, 2800, SKIN_INSIDE), Lip=colour(skin, 2500, 2950, LIP))
red.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
link(red, raw, "BaseColor")
link(number(skin, 2700, 3000, 0.25), raw, "Roughness")
# Not the face's: its inside would show behind the eyelids and the lips, and to an eye inside the head.
lined = node(skin, unreal.MaterialExpressionScalarParameter, 2500, 3300, parameter_name="InsideDrawn", default_value=0.0)
link(shape(skin, 2800, 3100, "return Side < 0.0 && D <= 0.0 ? Lined : 0.0;", Side=side, D=inside, Lined=lined), raw, "OpacityMask")
both = node(skin, unreal.MaterialExpressionBlendMaterialAttributes, 3300, 2600)
link(whole, both, "A")
link(raw, both, "B")
link(cover, both, "Alpha")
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
# 1 at the edge of an opening in the muscle, 0 away from it.
lip = shape(muscle, -600, 250, "return Side < 0.0 ? 0.0 : saturate(1.0 + Deep / %.3f);" % MUSCLE_LIP_CM, Deep=deep, Side=side)
picture = node(muscle, unreal.MaterialExpressionTextureSample, -900, -300, texture=unreal.load_asset(FOLDER + "/T_AnatomyMuscle_A"))
bumps = node(muscle, unreal.MaterialExpressionTextureSample, -900, 0, texture=unreal.load_asset(FOLDER + "/T_AnatomyMuscle_N"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
tinted = node(muscle, unreal.MaterialExpressionMultiply, -600, -300)
link(picture, tinted, "A", "RGB")
link(colour(muscle, -800, -150, MUSCLE_TINT), tinted, "B")
wet = shape(muscle, -450, 0, "return max(saturate((Noise - 0.35) * 2.0 + 0.4 * (1.0 - saturate(D / 0.5))) * %.3f, Lip * %.3f);" % (MUSCLE_BLOOD_SHARE, MUSCLE_LIP_BLOOD), Noise=noise, D=inside, Lip=lip)
bloody = node(muscle, unreal.MaterialExpressionLinearInterpolate, -250, -300)
link(tinted, bloody, "A")
link(colour(muscle, -450, -150, MUSCLE_BLOOD), bloody, "B")
link(wet, bloody, "Alpha")
shade = shape(muscle, -450, 250, "return Side < 0.0 ? %.3f : lerp(0.3, 1.0, saturate(D / 0.45)) * lerp(1.0, %.3f, Lip);" % (MUSCLE_INSIDE_SHADE, MUSCLE_LIP_SHADE), D=inside, Lip=lip, Side=side)
shaded = node(muscle, unreal.MaterialExpressionMultiply, -50, -300)
link(bloody, shaded, "A")
link(shade, shaded, "B")
lib.connect_material_property(shaded, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(bumps, "RGB", unreal.MaterialProperty.MP_NORMAL)
lib.connect_material_property(shape(muscle, -250, 100, "return lerp(0.45, 0.18, W);", W=wet), "", unreal.MaterialProperty.MP_ROUGHNESS)
# Open where a deep cut is. Its inside is drawn all over the body while there is any cut: the muscle has gaps, and through one
# the world behind the body would show.
many = node(muscle, unreal.MaterialExpressionScalarParameter, -500, 600, parameter_name="CutCount", default_value=0.0)
drawn = shape(muscle, -250, 450, "return (D > -%.2f && Deep <= 0.0) || (Side < 0.0 && Count > 0.5) ? 1.0 : 0.0;" % MUSCLE_ROUND_CM, D=inside, Deep=deep, Count=many, Side=side)
lib.connect_material_property(drawn, "", unreal.MaterialProperty.MP_OPACITY_MASK)
lib.set_material_usage(muscle, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)
lib.recompile_material(muscle)
save(muscle)

# ---- flesh cut across: bundles of muscle, the pale skin between them, and the grain of the fibres, wet
BUNDLES = """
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
float3 Meat = lerp(float3(0.10, 0.006, 0.006), float3(0.24, 0.022, 0.018), Best.z) * (0.8 + 0.35 * Grain);
float Blood = saturate(0.5 + 0.35 * sin(Bent.x * 1.1 + 0.7) + 0.35 * sin(Bent.y * 1.3 + Bent.z * 0.9));
float3 Seen = lerp(Meat, float3(0.30, 0.10, 0.08), Between * 0.3 * (1.0 - Blood));
return lerp(Seen, float3(0.085, 0.002, 0.002), Blood * 0.65);
"""
fresh(FOLDER + "/M_AedirMuscleCut")
flesh = tools.create_asset("M_AedirMuscleCut", FOLDER, unreal.Material, unreal.MaterialFactoryNew())
flesh.set_editor_property("two_sided", True)
meat = shape(flesh, -400, 0, BUNDLES, P=node(flesh, unreal.MaterialExpressionLocalPosition, -700, 0))
meat.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
lib.connect_material_property(meat, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(number(flesh, -400, 250, 0.22), "", unreal.MaterialProperty.MP_ROUGHNESS)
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
link(colour(bone, -650, 250, unreal.LinearColor(0.52, 0.40, 0.28, 1.0)), mix, "A")
link(colour(bone, -650, 400, unreal.LinearColor(0.22, 0.035, 0.02, 1.0)), mix, "B")
link(pores, mix, "Alpha")
lib.connect_material_property(mix, "", unreal.MaterialProperty.MP_BASE_COLOR)
lib.connect_material_property(number(bone, -350, 250, 0.4), "", unreal.MaterialProperty.MP_ROUGHNESS)
lib.recompile_material(bone)
save(bone)

# ---- the blood on the skin, thin over an open cut
blood = unreal.load_asset("/Game/Aedir/Materials/M_AedirBloodSkin")
mine = [e for e in unreal.ObjectIterator(unreal.MaterialExpression) if e.get_typed_outer(unreal.Material) == blood]
known = [e for e in mine if isinstance(e, unreal.MaterialExpressionCustom) and "Cuts.Load" in str(e.get_editor_property("code"))]
if known:
    # Thinned by an earlier run: only the code that reads the cuts is brought up to date.
    for code in known:
        code.set_editor_property("output_type", unreal.CustomMaterialOutputType.CMOT_FLOAT3)
        code.set_editor_property("code", CUT_CODE)
else:
    place = [e for e in mine if isinstance(e, unreal.MaterialExpressionVertexInterpolator)][0]
    amount = lib.get_material_property_input_node(blood, unreal.MaterialProperty.MP_OPACITY)
    inside, _, _ = cuts(blood, 200, 900, place)
    thin = shape(blood, 600, 900, "return A * lerp(1.0, %.3f, saturate(D * 6.0));" % BLOOD_OVER_CUT, A=amount, D=inside)
    lib.connect_material_property(thin, "", unreal.MaterialProperty.MP_OPACITY)
lib.recompile_material(blood)
save(blood)

# ---- the models: their materials, and their points kept where the game can read them (a limb cut off is made from them)
for name, slots in (("SK_AnatomyMuscle", {"Muscle": muscle}), ("SK_AnatomyBones", None)):
    mesh = unreal.load_asset("%s/%s" % (FOLDER, name))
    worn = []
    for slot in mesh.get_editor_property("materials"):
        called = str(slot.get_editor_property("material_slot_name"))
        mat = slots.get(called) if slots else unreal.load_asset("/Game/Characters/MaleSkeleton/Materials/%s" % called)
        if mat:
            slot.set_editor_property("material_interface", mat)
        worn.append(slot)
    mesh.set_editor_property("materials", worn)
    save(mesh)
    unreal.log_warning("OUT %s wears %s" % (name, [m.material_interface.get_name() if m.material_interface else None for m in mesh.materials]))

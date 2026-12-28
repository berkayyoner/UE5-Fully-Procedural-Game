import unreal

# The mark a blade leaves in the world (M_AedirStrikeCut), a decal the game lays on the face struck (UAedirStrikeMarks): a
# cut bitten into wood, or a scrape on iron. Its box is long along the cut: down the middle the cut's inside, the pale
# fibre of the wood under its bark or the bright metal under the iron's dark skin, faintly streaked across with the grain,
# split along its middle by the dark slit the edge bit down into, as wide as the bite was deep, narrowing to the ends;
# round it a crushed rim, darker, its edge a little ragged, fading out before the box ends. Its colours, how metal it is
# and how thin the cut lies are parameters, set per kind of surface by the game.
FOLDER = "/Game/Aedir/Materials"
NAME = "M_AedirStrikeCut"
lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

def node(mat, kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        unreal.log_warning("OUT could not link %s to %s.%s" % (a.get_name(), b.get_name(), pin))


path = FOLDER + "/" + NAME
# Made anew; nothing refers to it by more than its path, which stays.
if assets.does_asset_exist(path) and not assets.delete_asset(path):
    raise RuntimeError("could not delete %s to make it anew (is a game using it?)" % path)
mat = tools.create_asset(NAME, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_DEFERRED_DECAL)
# A decal blends over what lies under it: left opaque, it does not compile as one.
mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)

# p is the place in the box, -1 to 1 each way, squashed across the cut so it is long and thin; r how far out from the
# middle it lies.
uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -1500, 0)
params = {}
scalars = (("Squash", 6.0), ("Ragged", 0.06), ("InnerReach", 0.7), ("RimOpacity", 0.8), ("Grain", 0.18), ("InnerRoughness", 0.85), ("RimRoughness", 0.95), ("Metallic", 0.0), ("SlitWidth", 0.0))
for i, (n, v) in enumerate(scalars):
    params[n] = node(mat, unreal.MaterialExpressionScalarParameter, -1500, 150 + i * 90, parameter_name=n, default_value=v)
params["Inner"] = node(mat, unreal.MaterialExpressionVectorParameter, -1500, 900, parameter_name="Inner", default_value=unreal.LinearColor(0.62, 0.5, 0.32, 1.0))
params["Rim"] = node(mat, unreal.MaterialExpressionVectorParameter, -1500, 1050, parameter_name="Rim", default_value=unreal.LinearColor(0.11, 0.075, 0.04, 1.0))

centred = node(mat, unreal.MaterialExpressionSubtract, -1300, 0, const_b=0.5)
link(uv, centred, "A")
p = node(mat, unreal.MaterialExpressionMultiply, -1150, 0, const_b=2.0)
link(centred, p, "A")
px = node(mat, unreal.MaterialExpressionComponentMask, -1000, -100, r=True, g=False, b=False, a=False)
link(p, px, "")
py = node(mat, unreal.MaterialExpressionComponentMask, -1000, 50, r=False, g=True, b=False, a=False)
link(p, py, "")
squashed = node(mat, unreal.MaterialExpressionMultiply, -850, 50)
link(py, squashed, "A")
link(params["Squash"], squashed, "B")
pair = node(mat, unreal.MaterialExpressionAppendVector, -700, 0)
link(px, pair, "A")
link(squashed, pair, "B")
r = node(mat, unreal.MaterialExpressionLength, -550, 0)
link(pair, r, "")

# The cut's lips waver along it.
wave_in = node(mat, unreal.MaterialExpressionMultiply, -850, -250, const_b=4.3)
link(px, wave_in, "A")
wave = node(mat, unreal.MaterialExpressionSine, -700, -250, period=1.0)
link(wave_in, wave, "")
jag = node(mat, unreal.MaterialExpressionMultiply, -550, -250)
link(wave, jag, "A")
link(params["Ragged"], jag, "B")
reach = node(mat, unreal.MaterialExpressionAdd, -400, -250)
link(params["InnerReach"], reach, "A")
link(jag, reach, "B")
reach_out = node(mat, unreal.MaterialExpressionAdd, -250, -250, const_b=0.1)
link(reach, reach_out, "A")
past_inner = node(mat, unreal.MaterialExpressionSmoothStep, -100, -150)
link(reach, past_inner, "Min")
link(reach_out, past_inner, "Max")
link(r, past_inner, "Value")
inner = node(mat, unreal.MaterialExpressionOneMinus, 50, -150)
link(past_inner, inner, "")

# The crushed rim, fading out before the box's edge.
past_rim = node(mat, unreal.MaterialExpressionSmoothStep, -100, 100, const_min=0.85, const_max=1.0)
link(r, past_rim, "Value")
rim = node(mat, unreal.MaterialExpressionOneMinus, 50, 100)
link(past_rim, rim, "")
rim_seen = node(mat, unreal.MaterialExpressionMultiply, 200, 100)
link(rim, rim_seen, "A")
link(params["RimOpacity"], rim_seen, "B")
seen = node(mat, unreal.MaterialExpressionMax, 350, 50)
link(inner, seen, "A")
link(rim_seen, seen, "B")

# The grain: fine streaks across the cut, lighter and darker.
grain_in = node(mat, unreal.MaterialExpressionMultiply, -850, -450, const_b=31.0)
link(px, grain_in, "A")
grain_wave = node(mat, unreal.MaterialExpressionSine, -700, -450, period=1.0)
link(grain_in, grain_wave, "")
grain = node(mat, unreal.MaterialExpressionMultiply, -550, -450)
link(grain_wave, grain, "A")
link(params["Grain"], grain, "B")
grain_lift = node(mat, unreal.MaterialExpressionAdd, -400, -450, const_a=1.0)
link(grain, grain_lift, "B")
inner_colour = node(mat, unreal.MaterialExpressionMultiply, -250, -450)
link(params["Inner"], inner_colour, "A")
link(grain_lift, inner_colour, "B")

# The slit down the middle, narrowing to the cut's ends, in the shadow of the bite.
across = node(mat, unreal.MaterialExpressionAbs, -700, 200)
link(squashed, across, "")
px2 = node(mat, unreal.MaterialExpressionMultiply, -850, 300)
link(px, px2, "A")
link(px, px2, "B")
taper = node(mat, unreal.MaterialExpressionOneMinus, -700, 300)
link(px2, taper, "")
slit_reach = node(mat, unreal.MaterialExpressionMultiply, -550, 300)
link(params["SlitWidth"], slit_reach, "A")
link(taper, slit_reach, "B")
slit_soft = node(mat, unreal.MaterialExpressionMultiply, -400, 350, const_b=0.5)
link(slit_reach, slit_soft, "A")
past_slit = node(mat, unreal.MaterialExpressionSmoothStep, -250, 300)
link(slit_soft, past_slit, "Min")
link(slit_reach, past_slit, "Max")
link(across, past_slit, "Value")
slit = node(mat, unreal.MaterialExpressionOneMinus, -100, 300)
link(past_slit, slit, "")
slit_seen = node(mat, unreal.MaterialExpressionMultiply, 50, 300)
link(slit, slit_seen, "A")
link(inner, slit_seen, "B")
shadow = node(mat, unreal.MaterialExpressionMultiply, 200, -450, const_b=0.35)
link(params["Rim"], shadow, "A")

lips = node(mat, unreal.MaterialExpressionLinearInterpolate, 350, -300)
link(params["Rim"], lips, "A")
link(inner_colour, lips, "B")
link(inner, lips, "Alpha")
colour = node(mat, unreal.MaterialExpressionLinearInterpolate, 500, -300)
link(lips, colour, "A")
link(shadow, colour, "B")
link(slit_seen, colour, "Alpha")
rough = node(mat, unreal.MaterialExpressionLinearInterpolate, 500, 300)
link(params["RimRoughness"], rough, "A")
link(params["InnerRoughness"], rough, "B")
link(inner, rough, "Alpha")
for expr, prop in ((colour, unreal.MaterialProperty.MP_BASE_COLOR), (seen, unreal.MaterialProperty.MP_OPACITY), (rough, unreal.MaterialProperty.MP_ROUGHNESS), (params["Metallic"], unreal.MaterialProperty.MP_METALLIC)):
    if not lib.connect_material_property(expr, "", prop):
        unreal.log_warning("OUT could not link %s" % prop)

lib.recompile_material(mat)
assets.save_loaded_asset(mat)
unreal.log_warning("OUT saved %s, %d expressions" % (mat.get_path_name(), lib.get_num_material_expressions(mat)))

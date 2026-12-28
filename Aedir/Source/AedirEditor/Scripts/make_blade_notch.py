import unreal

# The mark of a nick in a steel edge (M_AedirBladeNotch), a decal the game lays through the blade at the edge where it met
# stone or steel (UAedirBladeNotchComponent). Its box is centred on the edge, long along it: the middle of the decal is the
# nick itself, steel torn out of the edge, dark and dull, its rim a little ragged; round it the steel is scraped bright,
# fading out over the rest of the box. The half of the box past the edge lies on nothing and draws nothing.
FOLDER = "/Game/Aedir/Materials"
NAME = "M_AedirBladeNotch"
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

# p is the place in the box, -1 to 1 each way, squashed across the edge so the nick is long along it; r how far out from
# the middle it lies.
uv = node(mat, unreal.MaterialExpressionTextureCoordinate, -1500, 0)
params = {}
for i, (n, v) in enumerate((("Squash", 1.6), ("Ragged", 0.07), ("NickReach", 0.4), ("ScrapeOpacity", 0.75), ("ScrapedRoughness", 0.18), ("TornRoughness", 0.7))):
    params[n] = node(mat, unreal.MaterialExpressionScalarParameter, -1500, 150 + i * 90, parameter_name=n, default_value=v)
params["Scraped"] = node(mat, unreal.MaterialExpressionVectorParameter, -1500, 750, parameter_name="Scraped", default_value=unreal.LinearColor(0.78, 0.78, 0.8, 1.0))
params["Torn"] = node(mat, unreal.MaterialExpressionVectorParameter, -1500, 900, parameter_name="Torn", default_value=unreal.LinearColor(0.05, 0.05, 0.055, 1.0))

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

# The torn rim of the nick: its reach wavers along the edge.
wave_in = node(mat, unreal.MaterialExpressionMultiply, -850, -250, const_b=3.7)
link(px, wave_in, "A")
wave = node(mat, unreal.MaterialExpressionSine, -700, -250, period=1.0)
link(wave_in, wave, "")
jag = node(mat, unreal.MaterialExpressionMultiply, -550, -250)
link(wave, jag, "A")
link(params["Ragged"], jag, "B")
reach = node(mat, unreal.MaterialExpressionAdd, -400, -250)
link(params["NickReach"], reach, "A")
link(jag, reach, "B")
reach_out = node(mat, unreal.MaterialExpressionAdd, -250, -250, const_b=0.08)
link(reach, reach_out, "A")
outside = node(mat, unreal.MaterialExpressionSmoothStep, -100, -150)
link(reach, outside, "Min")
link(reach_out, outside, "Max")
link(r, outside, "Value")
nick = node(mat, unreal.MaterialExpressionOneMinus, 50, -150)
link(outside, nick, "")

# The steel scraped bright round it, fading out to the box's edge.
fade = node(mat, unreal.MaterialExpressionSmoothStep, -100, 100, const_max=1.0)
link(params["NickReach"], fade, "Min")
link(r, fade, "Value")
fade_in = node(mat, unreal.MaterialExpressionOneMinus, 50, 100)
link(fade, fade_in, "")
scrape = node(mat, unreal.MaterialExpressionMultiply, 200, 100)
link(fade_in, scrape, "A")
link(outside, scrape, "B")
scrape_seen = node(mat, unreal.MaterialExpressionMultiply, 350, 100)
link(scrape, scrape_seen, "A")
link(params["ScrapeOpacity"], scrape_seen, "B")
seen = node(mat, unreal.MaterialExpressionAdd, 500, 50)
link(nick, seen, "A")
link(scrape_seen, seen, "B")
alpha = node(mat, unreal.MaterialExpressionSaturate, 650, 50)
link(seen, alpha, "")

colour = node(mat, unreal.MaterialExpressionLinearInterpolate, 500, -300)
link(params["Scraped"], colour, "A")
link(params["Torn"], colour, "B")
link(nick, colour, "Alpha")
rough = node(mat, unreal.MaterialExpressionLinearInterpolate, 500, 300)
link(params["ScrapedRoughness"], rough, "A")
link(params["TornRoughness"], rough, "B")
link(nick, rough, "Alpha")
metal = node(mat, unreal.MaterialExpressionConstant, 500, 450, r=1.0)
for expr, prop in ((colour, unreal.MaterialProperty.MP_BASE_COLOR), (alpha, unreal.MaterialProperty.MP_OPACITY), (rough, unreal.MaterialProperty.MP_ROUGHNESS), (metal, unreal.MaterialProperty.MP_METALLIC)):
    if not lib.connect_material_property(expr, "", prop):
        unreal.log_warning("OUT could not link %s" % prop)

lib.recompile_material(mat)
assets.save_loaded_asset(mat)
unreal.log_warning("OUT saved %s, %d expressions" % (mat.get_path_name(), lib.get_num_material_expressions(mat)))

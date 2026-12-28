# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=sky_bodies.py
# First make the moon faces: python Scripts/MakeMoonTextures.py Aedir/Saved/SkyTextures
# Brings the moon faces in and makes what AedirSkyBodiesComponent draws the sky's bodies with, in /Game/Aedir/Sky:
#   T_AedirMoon{Lesser,Greater}_{Albedo,Normal}  each moon's face straight on, north up (albedo sRGB, normals in the disc's
#                                                own frame).
#   M_AedirMoon       a moon on a solid card facing the eye: its disc, lit from the side the sun is on (SunInDisc, in the card's
#                     frame), its ground's brightness by how the light and the eye meet it (the flat full-moon look of
#                     dusty ground rather than a lit ball), its dark side faint (DarkLuminance), edge smoothed to the pixel.
#   M_AedirSunCorona  the corona round the hidden sun (CoronaStrength): streamers of pearly light thinning outwards, a thin
#                     pink rim at the sun's edge; and the diamond ring (RingStrength at RingAt, in sun radii on the card).
#   M_AedirMoonGlow   the soft glow round a moon (GlowLuminance, Tint), fading out to CardMoonRadii of its radii.
#   M_AedirStars      the inside of a sphere round the eye: stars turned with the sky (StarAxisX/Y/Z, the rows that turn
#                     a direction into the sky's own), the faint band of the galaxy, and the glow all round the horizon
#                     at totality (GlowColor); no stars in the moons' glare (MoonGlare0/1 the way, MoonGlare0/1Strength how strong).
# The moon is unlit and solid (masked), so the engine's haze and clouds lie over it as over any far ground. The corona and
# the stars are unlit and see-through, fogged per pixel by the haze ("Apply Fogging", which the engine names
# use_translucency_vertex_fog, on; per pixel by compute_fog_per_pixel) and covered by the clouds as far as the clouds lie in
# front of them; none writes velocity or takes light.
import os
import unreal

lib = unreal.MaterialEditingLibrary
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
FOLDER = "/Game/Aedir/Sky"
SOURCE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()), "SkyTextures")


def node(mat, kind, x, y, **props):
    e = lib.create_material_expression(mat, kind, x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, pin, out=""):
    if not lib.connect_material_expressions(a, out, b, pin):
        unreal.log_error("OUT could not link %s to %s.%s" % (a.get_name(), b.get_name(), pin))


def code_node(mat, x, y, code, kind, **pins):
    e = node(mat, unreal.MaterialExpressionCustom, x, y)
    inputs = []
    for name in pins:
        pin = unreal.CustomInput()
        pin.set_editor_property("input_name", name)
        inputs.append(pin)
    e.set_editor_property("inputs", inputs)
    e.set_editor_property("output_type", kind)
    e.set_editor_property("code", code)
    for name, source in pins.items():
        link(source, e, name)
    return e


def scalar(mat, x, y, name, value):
    return node(mat, unreal.MaterialExpressionScalarParameter, x, y, parameter_name=name, default_value=value)


def vector(mat, x, y, name, value):
    return node(mat, unreal.MaterialExpressionVectorParameter, x, y, parameter_name=name, default_value=value)


def mask(mat, x, y, source, r, g, b, a):
    e = node(mat, unreal.MaterialExpressionComponentMask, x, y, r=r, g=g, b=b, a=a)
    link(source, e, "")
    return e


def fresh_material(name, blend):
    path = "%s/%s" % (FOLDER, name)
    mat = unreal.load_asset(path) if assets.does_asset_exist(path) else tools.create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())
    lib.delete_all_material_expressions(mat)
    mat.set_editor_property("material_domain", unreal.MaterialDomain.MD_SURFACE)
    mat.set_editor_property("blend_mode", blend)
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    for prop, value in (("use_translucency_vertex_fog", True), ("compute_fog_per_pixel", True), ("apply_cloud_fogging", True),
                        ("output_translucent_velocity", False), ("enable_responsive_aa", False), ("allow_negative_emissive_color", False)):
        try:
            mat.set_editor_property(prop, value)
        except Exception as error:
            unreal.log_warning("OUT %s has no %s (%s)" % (name, prop, error))
    return mat


def save(asset):
    assets.save_loaded_asset(asset)
    unreal.log_warning("OUT saved %s" % asset.get_path_name())


def import_textures():
    tasks = []
    for moon in ("Lesser", "Greater"):
        for kind in ("Albedo", "Normal"):
            name = "T_AedirMoon%s_%s" % (moon, kind)
            task = unreal.AssetImportTask()
            task.set_editor_property("filename", os.path.join(SOURCE, name + ".png"))
            task.set_editor_property("destination_path", FOLDER)
            task.set_editor_property("destination_name", name)
            task.set_editor_property("replace_existing", True)
            task.set_editor_property("automated", True)
            task.set_editor_property("save", False)
            tasks.append(task)
    tools.import_asset_tasks(tasks)
    for moon in ("Lesser", "Greater"):
        albedo = unreal.load_asset("%s/T_AedirMoon%s_Albedo" % (FOLDER, moon))
        albedo.set_editor_property("srgb", True)
        # BC7 keeps the soft grey shading of the seas, which the default compression breaks into flat steps.
        albedo.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_BC7)
        albedo.set_editor_property("never_stream", True)
        # No lossy squeezing on top of BC7: it flattens the soft shading of the seas into patches.
        albedo.set_editor_property("lossy_compression_amount", unreal.TextureLossyCompressionAmount.TLCA_NONE)
        albedo.set_editor_property("compression_quality", unreal.TextureCompressionQuality.TCQ_HIGHEST)
        albedo.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD)
        normal = unreal.load_asset("%s/T_AedirMoon%s_Normal" % (FOLDER, moon))
        normal.set_editor_property("srgb", False)
        normal.set_editor_property("compression_settings", unreal.TextureCompressionSettings.TC_NORMALMAP)
        normal.set_editor_property("lod_group", unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP)
        normal.set_editor_property("never_stream", True)
        normal.set_editor_property("lossy_compression_amount", unreal.TextureLossyCompressionAmount.TLCA_NONE)
        normal.set_editor_property("compression_quality", unreal.TextureCompressionQuality.TCQ_HIGHEST)
        save(albedo)
        save(normal)


MOON_CODE = """
// The card's own frame: x right, y the moon's north, z towards the eye; the disc is radius 1.
float2 p = LocalPos.xy / 50.0 * CardMargin;
float r = length(p);
float pixel = max(length(float2(ddx(p.x), ddy(p.x))), 1e-5);
float edge = saturate((1.0 - r) / (1.5 * pixel) + 0.5);
float2 uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);
float3 ground = Albedo.Sample(AlbedoSampler, uv).rgb;
float2 slope = Normal.Sample(NormalSampler, uv).rg * 2.0 - 1.0;
float z = sqrt(saturate(1.0 - r * r));
float3 n = normalize(float3(p + slope * 0.6 * z, max(z, 1e-3)));
float3 toSun = normalize(SunInDisc);
float lightCos = saturate(dot(n, toSun));
float eyeCos = max(n.z, 0.05);
// Dusty ground (Lommel-Seeliger) mixed with a little of a plain matte surface.
float lit = lerp(lightCos, 2.0 * lightCos / (lightCos + eyeCos + 1e-4), 0.75);
float3 colour = ground * Tint * (lit * LitLuminance + DarkLuminance);
// The card is solid: the edge, and how much the clouds let through (Seen: 1 clear, 0 hidden behind thick cloud), are
// shown by leaving out pixels in a pattern that changes every frame, which the frame smoothing turns into a soft blend.
float2 pixelAt = Parameters.SvPosition.xy + View.StateFrameIndexMod8 * float2(5.588238, 3.217934);
float pattern = frac(52.9829189 * frac(dot(pixelAt, float2(0.06711056, 0.00583715))));
return float4(colour, step(pattern, edge * Seen) );
"""

CORONA_CODE = """
// In sun radii from the sun's middle, on the card facing the eye.
float2 p = LocalPos.xy / 50.0 * CardSunRadii;
float r = length(p);
float a = atan2(p.y, p.x);
float fadeOut = saturate(1.0 - r / CardSunRadii);
fadeOut *= fadeOut;
float3 light = 0;
if (CoronaStrength > 0.0)
{
    // The inner corona: a bright soft glow hugging the edge.
    float out1 = max(r, 1.0);
    float glow = 1.4 * exp(-(out1 - 1.0) * 7.0) + 0.35 * pow(out1, -5.0);
    // A few long petal streamers, wide at the base and narrowing, each its own length and strength, mostly about the
    // equator; the angle is bent a little with distance so they curve.
    float petals = 0.0;
    const float4 petal[5] = { float4(0.25, 1.0, 2.6, 0.30), float4(2.75, 0.8, 3.4, 0.26), float4(3.55, 0.55, 1.9, 0.22),
                              float4(5.9, 0.7, 2.2, 0.24), float4(1.35, 0.3, 1.1, 0.16) };
    for (int k = 0; k < 5; k++)
    {
        float bend = a - 0.05 * (out1 - 1.0) * (k % 2 == 0 ? 1.0 : -1.0);
        float gap = abs(frac((bend - petal[k].x) / 6.2831853 + 0.5) - 0.5) * 6.2831853;
        float width = petal[k].w * (1.0 - 0.45 * saturate((out1 - 1.0) / petal[k].z));
        petals += petal[k].y * exp(-pow(gap / width, 2.0)) * exp(-(out1 - 1.0) / petal[k].z) * pow(out1, -1.6);
    }
    // Fine threads all round: many faint, uneven, short wisps, longer under the petals.
    float threads = 0.5 + 0.5 * sin(a * 47.0 + 3.0 * sin(a * 7.0)) * (0.6 + 0.4 * sin(a * 83.0 + 1.3 + 2.0 * sin(a * 11.0)));
    threads = 0.55 + 0.45 * threads * (0.6 + 0.4 * sin(a * 29.0 + 5.0 * sin(a * 3.0)));
    float wisps = threads * pow(out1, -4.0) * 0.35;
    // Short thin plumes over the poles.
    float pole = exp(-pow(cos(a) / 0.35, 2.0));
    float plumes = pole * pow(saturate(sin(a * 36.0) * 0.5 + 0.5), 6.0) * exp(-(out1 - 1.0) * 2.5) * 0.25;
    float fromEdge = smoothstep(0.97, 1.02, r);
    float textured = (glow + wisps) * (0.85 + 0.15 * threads) + petals * (0.7 + 0.3 * threads) + plumes;
    light += CoronaStrength * textured * fromEdge * fadeOut * float3(1.0, 0.96, 0.9);
    // The thin pink rim of the sun's own atmosphere, just past its edge, brighter in a few places.
    light += CoronaStrength * 2.0 * (0.5 + 0.5 * sin(a * 3.0 + 1.1)) * exp(-pow((r - 1.006) / 0.006, 2.0)) * float3(1.0, 0.25, 0.35);
}
if (RingStrength > 0.0)
{
    // The last bead of the sun: a blinding point with a soft halo and faint rays.
    float2 d = p - RingAt.xy;
    float d2 = dot(d, d);
    float core = exp(-d2 * 80.0);
    float halo = 1.0 / (1.0 + d2 * 12.0);
    float2 ad = abs(d);
    float rays = exp(-ad.x * 40.0) * exp(-ad.y * 1.2) + exp(-ad.y * 40.0) * exp(-ad.x * 1.2);
    light += RingStrength * (4.0 * core + 0.15 * halo + 0.08 * rays) * fadeOut * float3(1.0, 0.97, 0.92);
    // The thin edge of the moon lit by the last of the sun, brightest beside the bead.
    float2 toBead = normalize(RingAt.xy + 1e-5);
    float beside = 0.15 + 0.85 * exp(-length(p / max(r, 1e-4) - toBead) * 2.5);
    light += RingStrength * 0.02 * beside * exp(-pow((r - 1.004) / 0.008, 2.0)) * fadeOut;
}
return light;
"""

STARS_CODE = """
float3 v = normalize(ViewDir);
float3 s = float3(dot(AxisX.xyz, v), dot(AxisY.xyz, v), dot(AxisZ.xyz, v));
float pixel = max(length(ddx(v)) + length(ddy(v)), 1e-5);
float3 light = 0;
if (Strength > 0.0)
{
    // Two layers: a sparse one holding the few bright stars, a denser one of stars at the edge of seeing. Each star's
    // brightness falls off steeply (most are faint), and each is a point the size of a pixel wherever it falls.
    for (int layer = 0; layer < 2; layer++)
    {
        float density = layer == 0 ? 60.0 : 200.0;
        float3 cell = floor(s * density);
        float3 h = frac(sin(float3(dot(cell, float3(127.1, 311.7, 74.7)), dot(cell, float3(269.5, 183.3, 246.1)), dot(cell, float3(113.5, 271.9, 124.6)))) * 43758.5453);
        // Where in its cell the star lies: a hash of its own, so it does not follow from whether the star is there or how
        // bright it is (that would line all stars up in a grid).
        float3 j = frac(sin(float3(dot(cell, float3(419.2, 371.9, 157.3)), dot(cell, float3(93.7, 507.1, 281.3)), dot(cell, float3(331.9, 61.7, 449.5)))) * 24634.6345);
        float3 centre = normalize((cell + 0.1 + 0.8 * j) / density);
        float apart = length(s - centre);
        float present = step(1.0 - (layer == 0 ? BrightShare : FaintShare), h.x);
        float bright = layer == 0 ? 1.4 * pow(h.y, 4.0) + 0.08 : FaintStrength * (0.03 + 0.1 * h.y * h.y);
        float size = max(pixel * 0.6, 2e-5);
        float spot = exp(-(apart * apart) / (size * size));
        float3 tint = lerp(float3(0.72, 0.82, 1.0), float3(1.0, 0.86, 0.68), h.z);
        light += present * bright * spot * tint;
    }
    // The faint band of the galaxy.
    float band = exp(-pow(s.z / 0.16, 2.0));
    float mottle = 0.5 + 0.5 * sin(s.x * 23.0 + sin(s.y * 17.0)) * sin(s.y * 29.0 + s.z * 13.0);
    light += band * mottle * 0.0025 * float3(0.85, 0.85, 1.0);
    // None in a moon's glare (xyz its way, w how lit it is), and dimmed low down through more air.
    float glare0 = Glare0 * exp(-acos(saturate(dot(v, MoonGlare0.xyz))) / 0.12);
    float glare1 = Glare1 * exp(-acos(saturate(dot(v, MoonGlare1.xyz))) / 0.16);
    light *= Strength * smoothstep(-0.02, 0.15, v.z) * saturate(1.0 - glare0 - glare1);
}
// The sunset glow all round the horizon while the sun is hidden.
float glow = exp(-max(v.z + 0.01, 0.0) / 0.07) * smoothstep(-0.06, 0.0, v.z);
light += GlowColor.rgb * glow;
return light;
"""


def make_moon():
    # Solid (masked), not see-through: the frame smoothing keeps its soft shading clean that way, and the haze and the
    # clouds lie over it like over any far ground.
    mat = fresh_material("M_AedirMoon", unreal.BlendMode.BLEND_MASKED)
    mat.set_editor_property("opacity_mask_clip_value", 0.5)
    mat.set_editor_property("two_sided", False)
    position = node(mat, unreal.MaterialExpressionLocalPosition, -900, -300)
    albedo = node(mat, unreal.MaterialExpressionTextureObjectParameter, -900, -150, parameter_name="Albedo",
                  texture=unreal.load_asset(FOLDER + "/T_AedirMoonLesser_Albedo"))
    normal = node(mat, unreal.MaterialExpressionTextureObjectParameter, -900, 50, parameter_name="Normal",
                  texture=unreal.load_asset(FOLDER + "/T_AedirMoonLesser_Normal"), sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_NORMAL)
    code = code_node(mat, -400, 0, MOON_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT4,
                     LocalPos=position,
                     CardMargin=scalar(mat, -900, 250, "CardMargin", 1.15),
                     SunInDisc=vector(mat, -900, 330, "SunInDisc", unreal.LinearColor(0.0, 0.0, 1.0, 0.0)),
                     Tint=vector(mat, -900, 480, "Tint", unreal.LinearColor(1.0, 1.0, 1.0, 1.0)),
                     LitLuminance=scalar(mat, -900, 630, "LitLuminance", 0.4),
                     DarkLuminance=scalar(mat, -900, 710, "DarkLuminance", 0.0),
                     Seen=scalar(mat, -900, 790, "Seen", 1.0),
                     Albedo=albedo, Normal=normal)
    lib.connect_material_property(mask(mat, -150, -50, code, True, True, True, False), "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.connect_material_property(mask(mat, -150, 80, code, False, False, False, True), "", unreal.MaterialProperty.MP_OPACITY_MASK)
    lib.recompile_material(mat)
    save(mat)


def make_corona():
    mat = fresh_material("M_AedirSunCorona", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("two_sided", False)
    code = code_node(mat, -400, 0, CORONA_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                     LocalPos=node(mat, unreal.MaterialExpressionLocalPosition, -900, -200),
                     CardSunRadii=scalar(mat, -900, -50, "CardSunRadii", 8.0),
                     CoronaStrength=scalar(mat, -900, 30, "CoronaStrength", 0.0),
                     RingStrength=scalar(mat, -900, 110, "RingStrength", 0.0),
                     RingAt=vector(mat, -900, 190, "RingAt", unreal.LinearColor(1.0, 0.0, 0.0, 0.0)))
    lib.connect_material_property(code, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(mat)
    save(mat)


MOON_GLOW_CODE = """
// In moon radii from the moon's middle, on the card facing the eye: a soft glow, strong at the disc's edge and fading
// smoothly to nothing at the card's edge, so no rim shows.
float2 p = LocalPos.xy / 50.0 * CardMoonRadii;
float r = max(length(p), 1.0);
float fadeOut = saturate(1.0 - r / CardMoonRadii);
fadeOut *= fadeOut;
float glow = (0.75 * exp(-(r - 1.0) * 2.2) + 0.25 * pow(r, -2.0)) * fadeOut;
return Tint * glow * GlowLuminance;
"""


def make_moon_glow():
    mat = fresh_material("M_AedirMoonGlow", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("two_sided", False)
    code = code_node(mat, -400, 0, MOON_GLOW_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                     LocalPos=node(mat, unreal.MaterialExpressionLocalPosition, -900, -200),
                     CardMoonRadii=scalar(mat, -900, -50, "CardMoonRadii", 7.0),
                     GlowLuminance=scalar(mat, -900, 30, "GlowLuminance", 0.0),
                     Tint=vector(mat, -900, 110, "Tint", unreal.LinearColor(1.0, 1.0, 1.0, 1.0)))
    lib.connect_material_property(code, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(mat)
    save(mat)


def make_stars():
    mat = fresh_material("M_AedirStars", unreal.BlendMode.BLEND_ADDITIVE)
    mat.set_editor_property("two_sided", True)
    camera = node(mat, unreal.MaterialExpressionCameraVectorWS, -1100, -200)
    # The camera vector points from the pixel to the eye; the way the eye looks is the other way.
    flip = node(mat, unreal.MaterialExpressionMultiply, -950, -200, const_b=-1.0)
    link(camera, flip, "A")
    code = code_node(mat, -400, 0, STARS_CODE, unreal.CustomMaterialOutputType.CMOT_FLOAT3,
                     ViewDir=flip,
                     AxisX=vector(mat, -900, -50, "StarAxisX", unreal.LinearColor(1.0, 0.0, 0.0, 0.0)),
                     AxisY=vector(mat, -900, 100, "StarAxisY", unreal.LinearColor(0.0, 1.0, 0.0, 0.0)),
                     AxisZ=vector(mat, -900, 250, "StarAxisZ", unreal.LinearColor(0.0, 0.0, 1.0, 0.0)),
                     Strength=scalar(mat, -900, 400, "StarStrength", 0.0),
                     GlowColor=vector(mat, -900, 480, "GlowColor", unreal.LinearColor(0.0, 0.0, 0.0, 0.0)),
                     FaintStrength=scalar(mat, -900, 930, "FaintStrength", 1.0),
                     BrightShare=scalar(mat, -900, 1380, "BrightShare", 0.03),
                     FaintShare=scalar(mat, -900, 1530, "FaintShare", 0.005),
                     Glare0=scalar(mat, -900, 1080, "MoonGlare0Strength", 0.0),
                     Glare1=scalar(mat, -900, 1230, "MoonGlare1Strength", 0.0),
                     MoonGlare0=vector(mat, -900, 630, "MoonGlare0", unreal.LinearColor(0.0, 0.0, 1.0, 0.0)),
                     MoonGlare1=vector(mat, -900, 780, "MoonGlare1", unreal.LinearColor(0.0, 0.0, 1.0, 0.0)))
    lib.connect_material_property(code, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    lib.recompile_material(mat)
    save(mat)


if not assets.does_directory_exist(FOLDER):
    assets.make_directory(FOLDER)
import_textures()
make_moon()
make_corona()
make_moon_glow()
make_stars()
unreal.log_warning("OUT sky bodies done")

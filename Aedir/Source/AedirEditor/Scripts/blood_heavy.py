# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=blood_heavy.py
# Heavy bleeding on the skin (M_AedirBloodSkin), over what blood_look.py, blood_flow.py and anatomy.py made of it. The tenth
# row of the data texture tells for each wound how much wider its runs are (x, 0 as they were), how far past the cut's ends
# its sheet of blood reaches (y, cm), how far round it the skin is smeared (z, cm; how thick, the ninth row's z) and, for
# blood that landed there from elsewhere, how much of its radius shows (w; 0 only a brim round a cut). With the row empty
# everything is drawn as before. Run again after anatomy.py, which writes the runs anew.
import unreal

mat = unreal.load_asset("/Game/Aedir/Materials/M_AedirBloodSkin")
lib = unreal.MaterialEditingLibrary
shaper = [e for e in unreal.ObjectIterator(unreal.MaterialExpressionCustom)
          if e.get_typed_outer(unreal.Material) == mat and "float Spot = IsBruise" in str(e.get_editor_property("code"))][0]
code = str(shaper.get_editor_property("code")).replace("\r\n", "\n")

SHEET = """        if (SheetCm > 0.05 && Half > 0.0 && (abs(Cross) > 0.3 || So.y > 0.0) && Deep < 5.5)
        {
            // Under the cut and past its ends, wider as it goes down, its lower edge uneven: it runs on as the runs.
            float Aside = dot(Q, Side);
            float T = clamp(abs(Cross) > 0.2 ? Aside / Cross : dot(Q, Cut.xyz), -Half, Half);
            float Down0 = dot(Q - Cut.xyz * T, Way);
            float Bends = 0.12 * So.y * (sin(Down0 * 0.55 + D.w * 2.1 + s) + 0.5 * sin(Down0 * 1.4 + D.w));
            float Wide0 = max(Half * abs(Cross) + So.y * lerp(0.2, 1.0, saturate(Down0 / max(SheetCm * 0.5, 1.0))) * (0.75 + 0.5 * Noise), 0.1);
            float U = (Aside - Bends) / Wide0;
            float Lobes = saturate(0.5 + 0.3 * sin(U * 3.7 + D.w * 1.7 + s * 2.3) + 0.2 * sin(U * 8.3 + D.w * 3.1) + 0.12 * sin(U * 17.0 + D.w));
            float Edge = SheetCm * pow(saturate(1.0 - U * U), 0.35) * lerp(0.35, 1.0, Lobes);
            if (abs(U) < 1.0 && Deep < 2.0 + 0.6 * max(Down0, 0.0)) R = max(R, saturate((Edge - Down0) / 0.35) * saturate((Down0 + 0.3) * 4.0) * saturate(Edge * 4.0) * saturate((1.0 - abs(U)) * Wide0 * 4.0));
        }
"""
SMEAR = """    // The skin all round a heavy wound smeared: thin, in patches, further down than up.
    if (IsBruise < 0.5 && So.z > 0.1)
    {
        float3 Qs = Qc;
        if (Streams > 0)
        {
            float3 Way0 = normalize(Data.Load(int3(i, 3, 0)).xyz + float3(0, 0, 1e-5));
            Qs -= Way0 * max(dot(Qc, Way0), 0.0) * 0.55;
        }
        float Off = length(Qs) / So.z;
        float Film = saturate((1.05 - pow(max(Off, 0.0001), 1.3) - 0.9 * (Noise * 0.6 + Fine * 0.4)) * 2.2) * lerp(0.4, 1.0, saturate(1.2 - Off)) * Data.Load(int3(i, 8, 0)).z
                   * saturate((So.z * 0.5 + 2.0 - abs(dot(Q, Nn.xyz))) * 0.8);
        RunDry = Film > Run ? 0.25 : RunDry;
        Run = max(Run, Film);
    }
"""


def swap(old, new):
    global code
    if code.count(old) != 1:
        raise RuntimeError("OUT the blood's code has %d of: %s" % (code.count(old), old[:80]))
    code = code.replace(old, new)


if "float4 So" not in code:
    swap("    float Brim = Half > 0.0 ? 0.080 : 1.0;\n", "    float4 So = Data.Load(int3(i, 9, 0));\n    float Brim = So.w > 0.0 ? So.w : Half > 0.0 ? 0.080 : 1.0;\n")
    a = code.index("        if (SheetCm > 0.05 && abs(Cross) > 0.3")
    b = code.index("        [loop] for (int k = 0; k < Runs; k++)")
    code = code[:a] + SHEET + code[b:]
    # Under a wide sheet its runs leave from all along its lower edge, and are as much wider as it bleeds heavier.
    swap("* saturate(Down / 1.5);\n            float Across", "* saturate(Down / 1.5) + (H1 * 2.0 - 1.0) * So.y * 0.8 * saturate(Down / 6.0);\n            float Across")
    swap("            Wide *= (1.0 + 0.500", "            Wide *= (1.0 + So.x) * (1.0 + 0.500")
    swap("    float Here = IsBruise > 0", SMEAR + "    float Here = IsBruise > 0")
    shaper.set_editor_property("code", code)
    lib.recompile_material(mat)
    unreal.EditorAssetLibrary.save_loaded_asset(mat)
    unreal.log_warning("OUT saved %s" % mat.get_path_name())
else:
    unreal.log_warning("OUT already heavy")

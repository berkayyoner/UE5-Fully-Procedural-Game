# UnrealEditor-Cmd Aedir.uproject -run=pythonscript -script=blood_spatter.py
# Makes M_Blood_Spatter: many small spots of blood in one decal, as many of them shown as drops have landed there.
# Its decal colour: when it began (r), its own number (g), the share of its spots that show (b), how round they are (a).
# It is built as M_Blood_Splat is: the makers come from blood_splat.py, only the code that draws the shape is its own.
import os
import sys
import unreal

D = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Source", "AedirEditor", "Scripts")
sys.path.insert(0, D)
src = open(os.path.join(D, "blood_splat.py"), encoding="utf-8").read()
src = src[:src.index('\nmake_splat("M_Blood_Splat"')]
code = '''
// Three layers of spots, each in its own turned grid of places; a spot shows once the share of drops has come to its own
// number, those near the middle a little sooner, so a patch thins out to its rim and never shows a border.
float Seed = DC.g * 61.0;
float Share = pow(saturate(DC.b), 0.75);
float Round = clamp(DC.a, 0.3, 1.0);
float2 P = UV * 2.0 - 1.0;
float Shape = 0.0;
float Late = 0.0;
for (int Layer = 0; Layer < 3; ++Layer)
{
    float Turn = Seed + Layer * 1.1;
    float2 S = float2(P.x * cos(Turn) - P.y * sin(Turn), P.x * sin(Turn) + P.y * cos(Turn)) * 4.6 + Layer * 17.3;
    float2 Cell = floor(S);
    for (int i = -1; i <= 1; ++i)
    {
        for (int j = -1; j <= 1; ++j)
        {
            float2 At = Cell + float2(i, j);
            float3 H = frac(sin(float3(dot(At, float2(127.1, 311.7)), dot(At, float2(269.5, 183.3)), dot(At, float2(419.2, 371.9))) + Seed + Layer * 7.7) * 43758.5453);
            float2 G = At + H.xy - Layer * 17.3;
            float2 Middle = float2(G.x * cos(Turn) + G.y * sin(Turn), -G.x * sin(Turn) + G.y * cos(Turn)) / 4.6;
            float Out = length(Middle);
            float Order = H.z * 0.62 + Out * Out * 0.42;
            if (Out < 0.93 && Order < Share)
            {
                float2 To = (P - Middle) * float2(Round, 1.0);
                float Wide = 0.027 * (0.85 + 0.3 * frac(H.x * 7.0 + H.y * 3.0));
                float Way = atan2(To.y, To.x);
                float Edge = Wide * (1.0 + 0.05 * sin(Way * 3.0 + H.z * 40.0) + 0.03 * sin(Way * 8.0 + H.x * 40.0));
                Shape = max(Shape, saturate((Edge - length(To)) / 0.006));
            }
        }
    }
}
float Dry = pow(saturate((Time - DC.r) / max(DrySeconds, 1.0)), 0.6);
return float3(Shape, Dry, 1.0);
'''
i = src.index('STAIN_CODE = """'); j = src.index('"""', i + 16)
src = src[:i] + 'STAIN_CODE = """' + code + src[j:]
src += '\nmake_splat("M_Blood_Spatter", False)\n'
exec(compile(src, "spatter", "exec"))

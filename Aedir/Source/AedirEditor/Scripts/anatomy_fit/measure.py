# Depth of the muscle and bone layers under the H body's skin, in the bind pose as the game draws them (leader pose).
# python measure.py <dir> [muscle.json] [bones.json]  -> table per region
import sys, json, numpy as np
sys.path.insert(0, sys.argv[1]); import geo
D = sys.argv[1]
MF = sys.argv[2] if len(sys.argv) > 2 else "muscle.json"
BF = sys.argv[3] if len(sys.argv) > 3 else "bones.json"
import os
BODY = os.environ.get("BODY", "body.json")
body = geo.load(f"{D}/{BODY}")
REG = ["chest", "belly", "back", "glutes", "arms", "forearms", "hands", "thighs", "calves", "feet", "neck"]
def region_of(name, front):
    n = name.lower()
    if "toe" in n or "ball" in n or "foot" in n or "ankle" in n: return "feet"
    if any(k in n for k in ("thumb", "index", "middle", "ring", "pinky", "hand", "wrist", "metacarpal")): return "hands"
    if "lowerarm" in n: return "forearms"
    if "upperarm" in n or "clavicle" in n or "shoulder" in n or "deltoid" in n: return "arms"
    if "calf" in n or "knee" in n: return "calves"
    if "thigh" in n: return "thighs"
    if "neck" in n or "head" in n: return "neck"
    if "pelvis" in n or "root" in n: return "belly" if front else "glutes"
    if "spine_04" in n or "spine_05" in n: return "chest" if front else "back"
    if "spine" in n: return "belly" if front else "back"
    return None
# body bind pose, each skin point's region from its strongest bone and its side of the trunk
sb = geo.strongest(body)
bi = {n: i for i, n in enumerate(body["names"])}
spine_y = np.interp(body["V"][:, 2], [93, 115, 135, 150], [body["M"][bi[b]][3, 1] for b in ("pelvis", "spine_02", "spine_05", "neck_01")])
skin = geo.Surface(body["V"], body["T"])
front = np.einsum("ij,j->i", skin.VN, [0, 1, 0]) > 0.2
front |= (body["V"][:, 1] > spine_y + 4)
front &= ~(skin.VN[:, 1] < -0.2)
vreg = np.array([region_of(body["names"][b], f) for b, f in zip(sb, front)], dtype=object)
neckz = body["M"][bi["neck_01"]][3, 2] - 9
vreg[(body["V"][:, 2] > neckz) & (np.abs(body["V"][:, 0]) < 8.5) & np.isin(vreg, ["chest", "back", "neck"])] = "neck"
def tri_region(t): return vreg[body["T"][t, 0]]
out = {}
MPL = os.environ.get("MPLACED"); BPL = os.environ.get("BPLACED")
mus = geo.load(f"{D}/{MF}")
Pm = np.load(MPL) if MPL else geo.follow(mus, body)
sm, tm, _ = skin.signed(Pm)                       # muscle points: + outside the skin
mreg = vreg[body["T"][tm, 0]]
below_head = ~geo.above_body(Pm, body)
near = (np.abs(sm) < 6) & below_head                              # muscle points within 6 cm of the skin (its outer shells)
# from the skin inward: closest muscle surface to each skin point, depth along the skin's normal (+ inside)
musS = geo.Surface(Pm, mus["T"])
dq, _, q = musS.signed(body["V"])
fat = -np.einsum("ij,ij->i", q - body["V"], skin.VN)   # + muscle lies under the skin
res = {"muscle": {}, "bone": {}}
bones = None
try:
    bones = geo.load(f"{D}/{BF}"); Pb = np.load(BPL) if BPL else geo.follow(bones, body)
    sbn, tb, _ = skin.signed(Pb); breg = vreg[body["T"][tb, 0]]
    # bone under muscle: a bone point's depth under the skin against the muscle's depth at that skin point
    bfat = fat[body["T"][tb, 0]]
    bover = (-sbn) < bfat
    bkeep = ~geo.above_body(Pb, body)                           # bone shallower than the muscle surface there
except FileNotFoundError:
    pass
rows = []
for r in REG:
    sk = vreg == r
    if sk.sum() == 0: print('no skin', r); continue
    mr = (mreg == r) & near
    row = dict(region=r, skin_pts=int(sk.sum()),
               fat_p5=np.percentile(fat[sk], 5), fat_med=np.median(fat[sk]), fat_p95=np.percentile(fat[sk], 95),
               skin_neg=100.0 * (fat[sk] < 0).mean(),
               mus_out=100.0 * (sm[mr] > 0).mean(), mus_out_max=sm[mr].max(), mus_n=int(mr.sum()))
    if bones is not None:
        br = (breg == r) & bkeep
        if br.sum():
            row.update(bone_n=int(br.sum()), bone_out=100.0 * (sbn[br] > 0).mean(), bone_min_depth=(-sbn[br]).min(),
                       bone_over_mus=100.0 * bover[br].mean(), bone_depth_p5=np.percentile(-sbn[br], 5))
    rows.append(row)
hdr = "region     skinpts  fat p5/med/p95 cm   skin pts w/ muscle OUT%  | muscle pts OUT%  max out cm"
print(hdr)
for w in rows:
    s = f"{w['region']:9s} {w['skin_pts']:6d}  {w['fat_p5']:6.2f}/{w['fat_med']:5.2f}/{w['fat_p95']:5.2f}   {w['skin_neg']:6.1f}%            | {w['mus_out']:6.1f}%  {w['mus_out_max']:6.2f}"
    if "bone_n" in w:
        s += f"  | bone OUT skin {w['bone_out']:5.1f}%  min depth {w['bone_min_depth']:6.2f}  p5 {w['bone_depth_p5']:5.2f}  over muscle {w['bone_over_mus']:5.1f}%"
    print(s)
json.dump(rows, open(f"{D}/measure_{BODY[:-5]}_{MF.replace('.json','')}.json", "w"), default=float, indent=1)
np.save(f"{D}/fat_{BODY[:-5]}_{MF.replace('.json','')}.npy", fat)

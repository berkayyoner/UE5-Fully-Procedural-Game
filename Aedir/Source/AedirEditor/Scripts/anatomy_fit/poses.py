# Depth of the layers in extreme poses: body and layers skinned by the same posed bones (as the game's leader pose).
# python poses.py <muscle bind.npy or -> <bones bind.npy or -> : '-' uses the meshes as they are now.
import sys, json, numpy as np; sys.path.insert(0, '.'); import geo
import os; BODY = os.environ.get('BODY', 'body.json')
body = geo.load(BODY); parents = [b['parent'] for b in json.load(open(BODY))['bones']]
mus = geo.load('muscle.json'); bon = geo.load('bones.json')
if sys.argv[1] != '-': mus['V'] = np.load(sys.argv[1])
if sys.argv[2] != '-': bon['V'] = np.load(sys.argv[2])
bi = {n: i for i, n in enumerate(body['names'])}
Ref = body['M']
def rot(axis, deg):
    a = np.radians(deg); axis = np.array(axis, float); axis /= np.linalg.norm(axis)
    x, y, z = axis; c, s = np.cos(a), np.sin(a); C = 1 - c
    R = np.array([[c + x*x*C, x*y*C - z*s, x*z*C + y*s], [y*x*C + z*s, c + y*y*C, y*z*C - x*s], [z*x*C - y*s, z*y*C + x*s, c + z*z*C]])
    return R.T  # row-vector form
def pose(spec):
    local = [Ref[i] @ np.linalg.inv(Ref[p]) if p >= 0 else Ref[i] for i, p in enumerate(parents)]
    C = [None] * len(Ref)
    for i, p in enumerate(parents):
        C[i] = local[i] @ C[p] if p >= 0 else local[i].copy()
        if body['names'][i] in spec:
            piv = C[i][3, :3].copy(); M = np.eye(4); M[:3, :3] = rot(*spec[body['names'][i]])
            T1 = np.eye(4); T1[3, :3] = -piv; T2 = np.eye(4); T2[3, :3] = piv
            C[i] = C[i] @ T1 @ M @ T2
    return np.array(C)
def skin(m, C):
    K = np.array([np.linalg.inv(m['M'][j]) @ C[bi[n]] for j, n in enumerate(m['names'])])
    Wd = geo.weights_dense(m); X = np.c_[m['V'], np.ones(len(m['V']))]
    out = np.zeros((len(X), 4))
    for b in np.nonzero(Wd.sum(0))[0]: out += Wd[:, b:b+1] * (X @ K[b])
    return out[:, :3]
# UE: x the body's left (+), y forward, z up
POSES = {
 'bind': {},
 'deep_crouch': {'thigh_l': ([1, 0, 0], -115), 'thigh_r': ([1, 0, 0], -115), 'calf_l': ([1, 0, 0], 140), 'calf_r': ([1, 0, 0], 140), 'foot_l': ([1, 0, 0], -30), 'foot_r': ([1, 0, 0], -30), 'spine_02': ([1, 0, 0], -20)},
 'arms_up': {'upperarm_l': ([0, 1, 0], -110), 'upperarm_r': ([0, 1, 0], 110), 'clavicle_l': ([0, 1, 0], -20), 'clavicle_r': ([0, 1, 0], 20), 'lowerarm_l': ([1, 0, 0], -40), 'lowerarm_r': ([1, 0, 0], -40)},
 'full_twist': {'spine_01': ([0, 0, 1], 12), 'spine_02': ([0, 0, 1], 12), 'spine_03': ([0, 0, 1], 12), 'spine_04': ([0, 0, 1], 12), 'spine_05': ([0, 0, 1], 12), 'neck_01': ([0, 0, 1], 15)},
}
REG = ['chest', 'belly', 'back', 'glutes', 'arms', 'forearms', 'hands', 'thighs', 'calves', 'feet', 'neck']
import importlib.util
spec = importlib.util.spec_from_file_location('m', 'measure.py')
src = open('measure.py').read()
region_of = {}
exec(src[src.index('def region_of'):src.index('# body bind pose')], region_of)
region_of = region_of['region_of']
sb = geo.strongest(body)
for name, sp in POSES.items():
    C = pose(sp)
    B = skin(body, C); Pm = skin(mus, C); Pb = skin(bon, C)
    S = geo.Surface(B, body['T'])
    # regions from the bind pose's skin points
    VN0 = geo.Surface(body['V'], body['T']).VN
    front = (VN0[:, 1] > 0.2) | (body['V'][:, 1] > 6); front &= ~(VN0[:, 1] < -0.2)
    vreg = np.array([region_of(body['names'][b], f) for b, f in zip(sb, front)], dtype=object)
    top = (B[:, 2].max() if name != 'arms_up' else body['V'][:, 2].max())
    head_m = ~geo.above_body(skin(mus, pose({})), body); head_b = ~geo.above_body(skin(bon, pose({})), body)
    sm, tm, _ = S.signed(Pm); sbn, tb, _ = S.signed(Pb)
    rm = vreg[body['T'][tm, 0]]; rb = vreg[body['T'][tb, 0]]
    nm = head_m & (np.abs(sm) < 6); nb = head_b
    line = f'{name:12s} muscle out: ' + ' '.join(f"{r[:5]} {100*(sm[nm & (rm==r)] > 0).mean():4.1f}%" for r in REG)
    print(line)
    w = np.argmax(np.where(nm, sm, -99)); print('             worst at', Pm[w].round(1), rm[w])
    print(f'{"":12s} worst muscle out {sm[nm].max():.2f} cm; bone out of skin {100*(sbn[nb] > 0).mean():.2f}% (worst {sbn[nb].max():.2f} cm)')

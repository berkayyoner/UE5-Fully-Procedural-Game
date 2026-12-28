# After the Blender wrap: mend the few points it threw off (the crotch), keep every layer its depth under the skin,
# and turn the points back into the layer's own bind pose (the game draws it with the H body's bones through its own).
# python post.py <layer muscle|bones> <wrapped.npy> <out_bind.npy> [min depth cm]
import sys, numpy as np; sys.path.insert(0, '.'); import geo
from scipy.spatial import cKDTree
layer, WR, OUT = sys.argv[1], sys.argv[2], sys.argv[3]
MIN = float(sys.argv[4]) if len(sys.argv) > 4 else 0.3
old = geo.load('oldbody.json'); new = geo.load('body.json'); L = geo.load(f'{layer}.json')
P0 = L['V']; P = np.load(WR)
# 1. Mend: where the wrap moved a point much further than the skin round it moved, or put it outside, take the smooth
#    blend of the nearby skin's own movement instead (Gaussian over the nearest old skin points).
disp = new['V'] - old['V']
tree = cKDTree(old['V'])
dist, idx = tree.query(P0, k=24)
sig = np.maximum(dist[:, :1], 2.0)
w = np.exp(-(dist / sig) ** 2); w /= w.sum(1, keepdims=True)
smooth = P0 + np.einsum('ik,ikj->ij', w, disp[idx])
skin_move = np.linalg.norm(disp[idx], axis=2).max(1)
skinN = geo.Surface(new['V'], new['T'])
s_wrap, _, _ = skinN.signed(P)
bad = ((np.linalg.norm(P - P0, axis=1) > skin_move * 1.25 + 0.3) | (s_wrap > -0.05)) & (P0[:, 2] < new['V'][:, 2].max() - 8)
# only points that were inside the old skin count as bad when outside now (the head stays as it was, see below)
P = np.where(bad[:, None], smooth, P)
# 2. The head above the body's skin (the face mesh covers it) keeps its old place, faded in over the neck.
top = new['V'][:, 2].max()
fade = (np.clip((P0[:, 2] - (top - 8)) / 6.0, 0, 1) * np.maximum(geo.neck_column(P0, new), (P0[:, 2] > top + 1)))[:, None]
P = P * (1 - fade) + P0 * fade
# 3. Depth floor: a point under the body's skin no shallower than MIN, pushed in along the skin's way out; again until
#    none is left (in the narrow crotch a push off one side can bring a point near the other).
def body_floor(P):
    body_zone = ~geo.above_body(P, new)
    pushed = np.zeros(len(P), bool)
    for it in range(8):
        s, t, q = skinN.signed(P)
        n = skinN.VN[skinN.T[t]].mean(1); n /= np.linalg.norm(n, axis=1, keepdims=True)
        push = body_zone & (s > -MIN + 0.01) & (np.abs(s) < 10)
        if not push.any(): break
        # a point outside goes to the closest skin point first, then in along that point's normal
        P[push] = q[push] - n[push] * MIN
        pushed |= push

    return P, pushed
P, pushed = body_floor(P)
push = pushed
# 3b. The head and the neck above the body lie under the face mesh's skin: the same floor against it.
face = geo.load('face.json'); faceS = geo.Surface(face['V'], geo.skin_only(face), wind=False)
sb_, _, _ = skinN.signed(P)
# not points already under the body's skin (the shoulders beside the neck)
head_zone = (P[:, 2] > top - 6) & ((P[:, 2] > top + 1) | (sb_ > -MIN))
for it in range(8):
    s, t, q = faceS.signed(P)
    n = faceS.VN[faceS.T[t]].mean(1); n /= np.linalg.norm(n, axis=1, keepdims=True)
    hp = head_zone & (s > -MIN + 0.01) & (np.abs(s) < 3)
    if not hp.any(): break
    P[hp] = q[hp] - n[hp] * MIN
    push |= hp
P, pushed2 = body_floor(P); push |= pushed2
print('%s: mended %d, pushed to depth %.2f: %d of %d' % (layer, int(bad.sum()), MIN, int(push.sum()), len(P)))
np.save(OUT.replace('_bind', '_placed'), P)
# 4. Into the layer's bind pose: V = P @ inv(sum w K), K = inv(layerRef_b) @ bodyRef_b
bi = {nm: i for i, nm in enumerate(new['names'])}
K = np.array([np.linalg.inv(L['M'][j]) @ new['M'][bi[nm]] for j, nm in enumerate(L['names'])])
Wd = geo.weights_dense(L)
B = np.einsum('ib,bjk->ijk', Wd, K) if Wd.shape[1] < 400 else None
X = np.c_[P, np.ones(len(P))]
V = np.einsum('ij,ijk->ik', X, np.linalg.inv(B))[:, :3]
chk = geo.follow(dict(L, V=V), new)
print('round trip error max %.4f cm' % np.abs(chk - P).max())
np.save(OUT, V)

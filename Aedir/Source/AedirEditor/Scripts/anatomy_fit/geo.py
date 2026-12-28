# Shared geometry: loading the ExportBody JSONs, leader-pose skinning, exact signed distance to a triangle mesh.
import json, numpy as np
from scipy.spatial import cKDTree
def load(path):
    d = json.load(open(path))
    names = [b["name"] for b in d["bones"]]
    M = np.array([np.array(b["m"]).reshape(4, 4) for b in d["bones"]])
    V = np.array([v[:3] for v in d["verts"]], float)
    W = [[(v[3 + k], v[4 + k]) for k in range(0, len(v) - 3, 2)] for v in d["verts"]]
    T = np.array(d["tris"]).reshape(-1, 3)
    return dict(names=names, M=M, V=V, W=W, T=T)
def strongest(m):
    return np.array([max(w, key=lambda x: x[1])[0] if w else 0 for w in m["W"]])
def weights_dense(m):
    nb = len(m["names"]); Wd = np.zeros((len(m["V"]), nb))
    for i, w in enumerate(m["W"]):
        s = sum(x[1] for x in w) or 1
        for b, wt in w: Wd[i, b] += wt / s
    return Wd
def follow(layer, body):
    # UE row-vector matrices: p_model = p_bone @ M. Layer point into its bone, out of the body's same-named bone.
    bi = {n: i for i, n in enumerate(body["names"])}
    K = np.array([np.linalg.inv(layer["M"][j]) @ body["M"][bi[n]] if n in bi else np.eye(4) for j, n in enumerate(layer["names"])])
    X = np.c_[layer["V"], np.ones(len(layer["V"]))]
    Wd = weights_dense(layer)
    out = np.zeros((len(X), 4))
    for b in np.nonzero(Wd.sum(0))[0]:
        out += Wd[:, b:b + 1] * (X @ K[b])
    return out[:, :3]
def tri_closest(p, a, b, c):
    ab, ac = b - a, c - a
    ap = p - a; d1 = (ab * ap).sum(1); d2 = (ac * ap).sum(1)
    bp = p - b; d3 = (ab * bp).sum(1); d4 = (ac * bp).sum(1)
    cp = p - c; d5 = (ab * cp).sum(1); d6 = (ac * cp).sum(1)
    va = d3 * d6 - d5 * d4; vb = d5 * d2 - d1 * d6; vc = d1 * d4 - d3 * d2
    den = va + vb + vc; den = np.where(np.abs(den) < 1e-18, 1e-18, den)
    res = a + ab * (vb / den)[:, None] + ac * (vc / den)[:, None]
    done = np.zeros(len(p), bool)
    def put(m, val):
        nonlocal done
        m = m & ~done; res[m] = val[m]; done |= m
    put((d1 <= 0) & (d2 <= 0), a)
    put((d3 >= 0) & (d4 <= d3), b)
    put((d6 >= 0) & (d5 <= d6), c)
    v = d1 / np.where(np.abs(d1 - d3) < 1e-18, 1e-18, d1 - d3)
    put((vc <= 0) & (d1 >= 0) & (d3 <= 0), a + ab * v[:, None])
    w = d2 / np.where(np.abs(d2 - d6) < 1e-18, 1e-18, d2 - d6)
    put((vb <= 0) & (d2 >= 0) & (d6 <= 0), a + ac * w[:, None])
    w2 = (d4 - d3) / np.where(np.abs((d4 - d3) + (d5 - d6)) < 1e-18, 1e-18, (d4 - d3) + (d5 - d6))
    put((va <= 0) & ((d4 - d3) >= 0) & ((d5 - d6) >= 0), b + (c - b) * w2[:, None])
    return res
class Surface:
    def __init__(self, V, T, wind=True):
        self.V, self.T, self.wind = V, T, wind
        A, B, C = V[T[:, 0]], V[T[:, 1]], V[T[:, 2]]
        N = np.cross(C - A, B - A); self.area = np.linalg.norm(N, axis=1)  # UE winding: this order points out
        self.N = N / np.maximum(self.area[:, None], 1e-12)
        # vertex normals (area weighted) for a smoother sign near edges
        VN = np.zeros_like(V)
        for k in range(3): np.add.at(VN, T[:, k], N)
        self.VN = VN / np.maximum(np.linalg.norm(VN, axis=1, keepdims=True), 1e-12)
        self.A, self.B, self.C = A, B, C
        self.tree = cKDTree((A + B + C) / 3)
    def signed(self, P, k=16):
        _, idx = self.tree.query(P, k=k)
        bd = np.full(len(P), np.inf); bq = np.zeros_like(P); bt = np.zeros(len(P), int)
        for c in range(k):
            t = idx[:, c]
            q = tri_closest(P, self.A[t], self.B[t], self.C[t])
            d = np.linalg.norm(P - q, axis=1); m = d < bd
            bd[m] = d[m]; bq[m] = q[m]; bt[m] = t[m]
        # sign from the barycentric blend of the vertex normals at the closest point (pseudo-normal)
        n = self.VN[self.T[bt]].mean(1)
        s = np.einsum("ij,ij->i", P - bq, n)
        sign = np.where(s >= 0, 1.0, -1.0)
        # where the skin folds onto itself (the thighs touching at the crotch) the nearest face can be either side:
        # points that read as outside are checked by their winding number about the whole skin
        chk = np.nonzero(sign > 0)[0]
        if self.wind and len(chk):
            w = self.winding(P[chk])
            sign[chk[w > 0.5]] = -1.0
        return sign * bd, bt, bq
    def winding(self, P, chunk=256):
        # generalized winding number (sum of solid angles / 4 pi), UE winding: faces wound so B,C swapped points out
        out = np.zeros(len(P))
        A, B, C = self.A, self.C, self.B
        for i in range(0, len(P), chunk):
            p = P[i:i + chunk, None, :]
            a, b, c = A[None] - p, B[None] - p, C[None] - p
            la, lb, lc = np.linalg.norm(a, axis=2), np.linalg.norm(b, axis=2), np.linalg.norm(c, axis=2)
            det = np.einsum('ijk,ijk->ij', a, np.cross(b, c))
            den = la * lb * lc + np.einsum('ijk,ijk->ij', a, b) * lc + np.einsum('ijk,ijk->ij', b, c) * la + np.einsum('ijk,ijk->ij', c, a) * lb
            out[i:i + chunk] = np.arctan2(det, den).sum(1) / (2 * np.pi)
        return out
def skin_only(m):
    # the largest connected piece (points welded by place): the face mesh's skin without its eyes, teeth and lashes
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    V, T = m['V'], m['T']
    _, inv = np.unique(np.round(V, 3), axis=0, return_inverse=True); inv = inv.ravel(); Tw = inv[T]; n = inv.max() + 1
    r = np.r_[Tw[:, 0], Tw[:, 1], Tw[:, 2]]; c = np.r_[Tw[:, 1], Tw[:, 2], Tw[:, 0]]
    _, lab = connected_components(coo_matrix((np.ones(len(r)), (r, c)), shape=(n, n)), directed=False)
    tl = lab[Tw[:, 0]]
    return T[tl == np.argmax(np.bincount(tl))]
def above_body(P, body, below=2.0):
    # points of the head and the neck above the body mesh's top (which the face mesh covers): inside the neck's
    # column (11 cm round the neck bone) and higher than its top less `below` cm; the shoulders beside it are body.
    bi = {n: i for i, n in enumerate(body['names'])}
    nk = body['M'][bi['neck_01']][3, :3]; top = body['V'][:, 2].max()
    r = np.hypot(P[:, 0] - nk[0], P[:, 1] - nk[1])
    return (P[:, 2] > top - below) & ((r < 11) | (P[:, 2] > top + 1))
def neck_column(P, body):
    bi = {n: i for i, n in enumerate(body['names'])}
    nk = body['M'][bi['neck_01']][3, :3]
    return np.clip((12 - np.hypot(P[:, 0] - nk[0], P[:, 1] - nk[1])) / 3.0, 0, 1)

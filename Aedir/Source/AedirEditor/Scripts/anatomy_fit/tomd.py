# Moved soft points -> the mesh's own source points (MeshPoints -Dump order), matched by place; writes the -Set file.
# python tomd.py <layer> <bind.npy> <md_dump.txt> <out.txt>
import sys, numpy as np; sys.path.insert(0, '.'); import geo
from scipy.spatial import cKDTree
layer, BIND, MD, OUT = sys.argv[1:5]
L = geo.load(f'{layer}.json'); V = np.load(BIND)
M = np.loadtxt(MD)
d, i = cKDTree(L['V']).query(M)
print('%s: %d source points, %d soft; match distance max %.4f cm' % (layer, len(M), len(L['V']), d.max()))
# source points no soft point stands on (not drawn) move with the nearest soft point
print('unmatched source points (moved with their nearest):', int((d >= 0.01).sum()))
# soft points at one place must agree on where they go
delta = V - L['V']
N = M + delta[i]
np.savetxt(OUT, N, fmt='%.5f')
print('moved median %.2f max %.2f cm' % (np.median(np.linalg.norm(delta[i], axis=1)), np.linalg.norm(delta[i], axis=1).max()))

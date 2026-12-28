# Muscle and bone of the head and neck against the face mesh's skin (which covers the head and the neck above the body).
import sys, numpy as np; sys.path.insert(0, '.'); import geo
face = geo.load('face.json'); body = geo.load('body.json')
print('face', len(face['V']), face['V'].min(0).round(1), face['V'].max(0).round(1))
S = geo.Surface(face['V'], geo.skin_only(face), wind=False)
for layer, f in (('muscle', sys.argv[1]), ('bones', sys.argv[2])):
    L = geo.load(f'{layer}.json')
    P = geo.follow(L, body) if f == '-' else np.load(f)
    s, t, q = S.signed(P)
    zt = face['V'][:, 2]
    for name, lo, hi in (('neck (face mesh)', body['V'][:, 2].max() - 6, 158), ('head', 158, 200)):
        m = (P[:, 2] > lo) & (P[:, 2] < hi) & (np.abs(s) < 6)
        if m.sum() == 0: continue
        print('%-7s %-17s n %6d  out %5.1f%%  worst out %5.2f  depth p5 %5.2f med %5.2f' % (layer, name, m.sum(), 100 * (s[m] > 0).mean(), s[m].max(), np.percentile(-s[m], 5), np.median(-s[m])))

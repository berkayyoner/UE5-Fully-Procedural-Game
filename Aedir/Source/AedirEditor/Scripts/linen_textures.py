# python -I linen_textures.py <Fabric036 folder> <Fabric001 folder> <out folder>
# The braies' linen from two scanned fabrics (ambientCG, CC0; see CREDITS.md), as tiling maps M_AedirLinen reads:
# - the weave from Fabric036, an uneven plain weave with slubbed threads: its normal as it is (DirectX, green down), and
#   in one map its light and dark round its middle (red, 0.5 the mean), its roughness (green) and its occlusion (blue);
# - the wear from Fabric001, old crumpled linen: only what is larger than its threads, so its weave does not beat against
#   the first: the creases as a normal, the mottling (red), the roughness (green) and broad blotches (blue).
# Fabric001 is 1448 wide by 2048 high; it is stretched square here and squeezed back in the material (WornAspect), its
# normal's slopes across scaled to match.
import sys, os
import numpy as np
from PIL import Image
weave_dir, worn_dir, out = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(out, exist_ok=True)
SIZE = 2048
THREAD_PX = 9.0          # Fabric001's thread pitch across, measured off its height map (160 to its width)
CREASE_SIGMA = THREAD_PX * 0.7
BLOTCH_SIGMA = 90.0
DETAIL_SPAN = 4.0        # the light and dark are kept to this many of their spreads either side of the middle


def find(folder, part):
    for name in os.listdir(folder):
        if part in name:
            return os.path.join(folder, name)
    raise SystemExit("no %s in %s" % (part, folder))


def grey(path, size=None):
    im = Image.open(path).convert("L")
    if size:
        im = im.resize(size, Image.LANCZOS)
    return np.asarray(im).astype(np.float64) / 255.0


def centred(a):
    # Round 0.5 at the mean, DETAIL_SPAN spreads either way to the ends.
    return np.clip(0.5 + (a - a.mean()) / (2.0 * DETAIL_SPAN * a.std() + 1e-9), 0.0, 1.0)


def blur(a, sigma):
    # In frequency, which wraps round by itself, so the tile stays a tile.
    fy = np.fft.fftfreq(a.shape[0])[:, None]
    fx = np.fft.rfftfreq(a.shape[1])[None, :]
    kernel = np.exp(-2.0 * (np.pi * sigma) ** 2 * (fx ** 2 + fy ** 2))
    return np.fft.irfft2(np.fft.rfft2(a) * kernel, s=a.shape)


def save(arr, name):
    Image.fromarray((np.clip(arr, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(out, name + ".png"))
    print("%s: mean %s, spread %s" % (name, np.round(arr.reshape(-1, arr.shape[-1]).mean(0), 3), np.round(arr.reshape(-1, arr.shape[-1]).std(0), 3)))


# ---- the weave
w_col = grey(find(weave_dir, "_Color"))
w_rough = grey(find(weave_dir, "_Roughness"))
w_ao = grey(find(weave_dir, "_AmbientOcclusion"))
w_nrm = Image.open(find(weave_dir, "_NormalDX")).convert("RGB")
w_nrm.save(os.path.join(out, "T_AedirLinenWeave_N.png"))
save(np.stack([centred(w_col), w_rough, w_ao], -1), "T_AedirLinenWeave_M")

# ---- the wear, stretched square
sq = (SIZE, SIZE)
o_col = grey(find(worn_dir, "_Color"), sq)
o_rough = grey(find(worn_dir, "_Roughness"), sq)
o_height = grey(find(worn_dir, "_Displacement"), sq)
stretch = SIZE / 1448.0
# The creases: the height map with the threads blurred out, its slopes as a normal (DirectX: green down).
h = blur(o_height, CREASE_SIGMA * 1.2)
gy, gx = np.gradient(h)
STRENGTH = 70.0
nx, ny = -gx * STRENGTH * stretch, gy * STRENGTH
nz = np.ones_like(nx)
ln = np.sqrt(nx ** 2 + ny ** 2 + nz ** 2)
save(np.stack([nx / ln * 0.5 + 0.5, ny / ln * 0.5 + 0.5, nz / ln * 0.5 + 0.5], -1), "T_AedirLinenWorn_N")
mottle = centred(blur(o_col, CREASE_SIGMA * 1.2))
blotch = centred(blur(o_col, BLOTCH_SIGMA))
save(np.stack([mottle, blur(o_rough, CREASE_SIGMA), blotch], -1), "T_AedirLinenWorn_M")

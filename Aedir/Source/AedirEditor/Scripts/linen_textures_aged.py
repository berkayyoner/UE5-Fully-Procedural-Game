# python -I linen_textures_aged.py <out folder>
# The coarse hand-woven linen of the aged braies, made from nothing but numbers (no scan), as tiling maps for
# M_AedirLinenAged:
# - T_AedirLinenCoarse_N / _M: a plain weave of THREADS x THREADS, every thread of its own thickness and tone, thinning and
#   thickening along its way: normal (DirectX, green down); light and dark round 0.5 (red), roughness (green), occlusion (blue);
# - T_AedirLinenSlub_N / _M: what is seen from a few steps off, on a tile of SLUB_CM: thick places in single threads
#   (slubs) and bands of thicker and thinner threads: normal; light and dark (red), yellowing blotches (green),
#   grime blotches (blue).
import os
import sys
import numpy as np
from PIL import Image
OUT = sys.argv[1]
os.makedirs(OUT, exist_ok=True)
SIZE = 2048
THREADS = 128
WIDTH_SPREAD = 0.26      # how unlike each other the threads' thicknesses are
SLUB_CM = 40.0
rng = np.random.default_rng(17)


def blur(a, sx, sy=None):
    sy = sx if sy is None else sy
    fy, fx = np.fft.fftfreq(a.shape[0])[:, None], np.fft.rfftfreq(a.shape[1])[None, :]
    return np.fft.irfft2(np.fft.rfft2(a) * np.exp(-2.0 * np.pi ** 2 * ((sx * fx) ** 2 + (sy * fy) ** 2)), s=a.shape)


def noise(sx, sy=None):
    a = blur(rng.standard_normal((SIZE, SIZE)), sx, sy)
    return a / a.std()


def normal(h, strength):
    # The central difference wraps round, so the tile stays a tile.
    gx, gy = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * 0.5, (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * 0.5
    n = np.stack([-gx * strength, gy * strength, np.ones_like(h)], -1)
    return n / np.linalg.norm(n, axis=-1, keepdims=True) * 0.5 + 0.5


def save(a, name):
    Image.fromarray((np.clip(a, 0, 1) * 255 + 0.5).astype(np.uint8)).save(os.path.join(OUT, name + ".png"))
    print(name, "mean", np.round(a.reshape(-1, 3).mean(0), 3), "spread", np.round(a.reshape(-1, 3).std(0), 3))


def threads():
    """For each pixel across: which thread it is in, how far off its middle (-1 to 1), and each thread's thickness."""
    w = np.exp(rng.normal(0, WIDTH_SPREAD, THREADS))
    w[rng.random(THREADS) < 0.05] *= 1.5
    edge = np.concatenate([[0], np.cumsum(w)]) / w.sum() * SIZE
    x = np.arange(SIZE) + 0.5
    i = np.clip(np.searchsorted(edge, x, side="right") - 1, 0, THREADS - 1)
    return i, (x - edge[i]) / (edge[i + 1] - edge[i]) * 2 - 1, w / w.mean()


# ---- the weave
ix, ux, wx = threads()
iy, uy, wy = threads()
over = np.where((ix[None, :] + iy[:, None]) % 2 == 0, 1.0, -1.0)
along_x, along_y = noise(40, 3), noise(3, 40)      # thickness wandering along each thread
swell_warp, swell_weft = 1 + 0.10 * along_y, 1 + 0.10 * along_x
round_warp = np.sqrt(np.clip(1 - (ux[None, :] / (0.93 * swell_warp)) ** 2, 0, 1))
round_weft = np.sqrt(np.clip(1 - (uy[:, None] / (0.93 * swell_weft)) ** 2, 0, 1))
warp = round_warp * wx[ix][None, :] * 0.55 + 0.45 * over * np.cos(uy[:, None] * np.pi / 2)
weft = round_weft * wy[iy][:, None] * 0.55 - 0.45 * over * np.cos(ux[None, :] * np.pi / 2)
warp, weft = np.where(round_warp > 0, warp, -0.6), np.where(round_weft > 0, weft, -0.6)
h = np.maximum(warp, weft)
top_warp = warp >= weft
fibre = np.where(top_warp, noise(1.0, 9), noise(9, 1.0))
h = blur(h, 0.9) + 0.02 * fibre
tone = np.where(top_warp, rng.normal(0, 1, THREADS)[ix][None, :], rng.normal(0, 1, THREADS)[iy][:, None])
light = 0.5 + 0.05 * tone + 0.035 * fibre + 0.16 * np.clip(h - np.median(h), -1.2, 0.6)
occ = np.clip(1.0 + 0.75 * np.minimum(h - np.median(h), 0), 0.25, 1)
save(normal(h, 3.2), "T_AedirLinenCoarse_N")
save(np.stack([light - light.mean() + 0.5, np.clip(0.9 - 0.05 * fibre * 0.5, 0, 1), occ], -1), "T_AedirLinenCoarse_M")

# ---- the slubs
px = SIZE / SLUB_CM
yy, xx = np.mgrid[:SIZE, :SIZE]
slub = np.zeros((SIZE, SIZE))
for _ in range(210):
    cx, cy = rng.random(2) * SIZE
    long, wide, up = rng.uniform(1.5, 7.0) * px, rng.uniform(0.16, 0.38) * px, rng.uniform(0.4, 1.0)
    dx, dy = (xx - cx + SIZE / 2) % SIZE - SIZE / 2, (yy - cy + SIZE / 2) % SIZE - SIZE / 2
    if rng.random() > 0.6:
        dx, dy = dy, dx
    near = (abs(dx) < long * 1.2) & (abs(dy) < wide * 3)
    slub[near] += (up * np.exp(-np.abs(dx[near] / (long * 0.5)) ** 2.6 - (dy[near] / (wide * 0.6)) ** 2))
bands = 0.5 * noise(6.0 * px, 0.11 * px) + 0.5 * noise(0.11 * px, 6.0 * px)
height = 0.6 * np.clip(slub, 0, 1.3) + 0.22 * bands + 0.35 * noise(0.9 * px)
save(normal(height, 7.0), "T_AedirLinenSlub_N")
tone = 0.5 + 0.13 * np.clip(slub, 0, 1.2) + 0.06 * bands
blotch = 0.5 + 0.17 * (0.7 * noise(3.2 * px) + 0.45 * noise(1.2 * px))
grime = 0.5 + 0.17 * (0.6 * noise(2.2 * px) + 0.4 * noise(0.7 * px) + 0.25 * noise(0.2 * px))
save(np.stack([tone - tone.mean() + 0.5, blotch, grime], -1), "T_AedirLinenSlub_M")

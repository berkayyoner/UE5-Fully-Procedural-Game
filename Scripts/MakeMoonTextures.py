# Makes the faces of Aedir's two moons from noise, so they can be built again at any time.
# Usage: python MakeMoonTextures.py <output folder>
# Each moon always shows the planet the same face. For each it writes, as seen straight on (the disc as it stands in the
# sky, north up):
#   T_AedirMoon<Name>_Albedo.png  how much light the ground gives back, in sRGB, carried on past the disc's edge;
#   T_AedirMoon<Name>_Normal.png  the slope of its ground (craters, rims, basins), as a tangent normal map in the disc's own
#                                 frame (x right, y up), carried on past the disc's edge.
# The lesser moon, the one that crosses the sun, is small, dark and rugged, crater on crater, a dull brownish grey with no seas. The greater, the bright night
# moon, is larger and brighter, with dark lava seas over a pale cratered highland and a few young rayed craters.

import os
import sys

import numpy as np
from PIL import Image

SIZE = 1024


def sphere_points(size):
    """The visible half of the sphere, one point per pixel (x right, y up, z towards the eye)."""
    axis = (np.arange(size) + 0.5) / size * 2.0 - 1.0
    x, y = np.meshgrid(axis, -axis)
    r2 = x * x + y * y
    inside = r2 < 1.0
    z = np.sqrt(np.clip(1.0 - r2, 0.0, 1.0))
    return x, y, z, inside


def waves(random, points, count, low, high, falloff):
    """Smooth noise on the sphere: a sum of plane waves of rising frequency and falling strength."""
    x, y, z = points
    out = np.zeros_like(x)
    total = 0.0
    for k in range(count):
        frequency = low * (high / low) ** (k / max(count - 1, 1))
        direction = random.normal(size=3)
        direction /= np.linalg.norm(direction)
        weight = frequency ** -falloff
        out += weight * np.sin(frequency * (direction[0] * x + direction[1] * y + direction[2] * z) + random.uniform(0, 2 * np.pi))
        total += weight
    return out / total


def craters(random, points, inside, count, smallest, largest, slope, depth, rays=0):
    """Height and brightness of a crater-strewn surface: bowls with raised rims and ejecta, sizes by a power law."""
    x, y, z = points
    height = np.zeros_like(x)
    bright = np.zeros_like(x)
    size = x.shape[0]
    u = random.uniform(size=count)
    radii = (smallest ** -slope + u * (largest ** -slope - smallest ** -slope)) ** (-1.0 / slope)
    radii = np.sort(radii)[::-1]
    for index, radius in enumerate(radii):
        centre = random.normal(size=3)
        centre /= np.linalg.norm(centre)
        if centre[2] < -radius:
            continue
        reach = radius * 2.5
        # The pixels the crater can touch, by where its centre falls on the disc.
        cx = (centre[0] + 1.0) * 0.5 * size
        cy = (1.0 - centre[1]) * 0.5 * size
        half = int(reach * 0.5 * size) + 2
        x0, x1 = max(int(cx) - half, 0), min(int(cx) + half, size)
        y0, y1 = max(int(cy) - half, 0), min(int(cy) + half, size)
        if x0 >= x1 or y0 >= y1:
            continue
        px, py, pz = x[y0:y1, x0:x1], y[y0:y1, x0:x1], z[y0:y1, x0:x1]
        cosine = np.clip(px * centre[0] + py * centre[1] + pz * centre[2], -1.0, 1.0)
        t = np.arccos(cosine) / radius
        near = t < 2.5
        if not near.any():
            continue
        fresh = random.uniform(0.3, 1.0) if index > count * 0.02 else random.uniform(0.15, 0.5)
        bowl = np.where(t < 1.0, (t * t - 1.0), 0.0)
        rim = 0.35 * np.exp(-((t - 1.0) / 0.18) ** 2)
        ejecta = np.where(t > 1.0, 0.12 * np.exp(-(t - 1.0) * 2.2), 0.0)
        # Big ones have flat floors and a central peak.
        if radius > largest * 0.35:
            bowl = np.where(t < 0.55, -0.7 + 0.25 * np.exp(-(t / 0.12) ** 2), bowl)
        profile = (bowl + rim + ejecta) * radius * depth * fresh
        height[y0:y1, x0:x1] += np.where(near, profile, 0.0)
        bright[y0:y1, x0:x1] += np.where(near & (t < 1.3), 0.08 * fresh * np.exp(-((t - 1.0) / 0.3) ** 2), 0.0)
    # A few young craters throw bright rays across the face: each ray its own length, broken into patches along it.
    broken = np.clip(0.45 + 2.0 * waves(random, points, 10, 20.0, 140.0, 0.3), 0.0, 1.0) if rays else None
    for _ in range(rays):
        centre = random.normal(size=3)
        centre[2] = abs(centre[2]) + 0.3
        centre /= np.linalg.norm(centre)
        cosine = np.clip(x * centre[0] + y * centre[1] + z * centre[2], -1.0, 1.0)
        distance = np.arccos(cosine)
        # The bearing round the crater, from a frame on the sphere at its centre.
        east = np.cross([0.0, 0.0, 1.0] if abs(centre[2]) < 0.9 else [1.0, 0.0, 0.0], centre)
        east /= np.linalg.norm(east)
        north = np.cross(centre, east)
        bearing = np.arctan2(x * north[0] + y * north[1] + z * north[2], x * east[0] + y * east[1] + z * east[2])
        streaks = np.zeros_like(x)
        reach = random.uniform(0.3, 0.8)
        for _ in range(24):
            angle = random.uniform(-np.pi, np.pi)
            width = random.uniform(0.01, 0.04)
            length = reach * random.uniform(0.2, 1.0)
            gap = np.angle(np.exp(1j * (bearing - angle)))
            streaks += np.exp(-(gap / width) ** 2) * np.exp(-(distance / length) ** 2) * random.uniform(0.4, 1.0)
        bright += 0.08 * np.clip(streaks, 0.0, 1.0) * broken * (distance > 0.02)
        bright += 0.2 * np.exp(-(distance / 0.025) ** 2)
    return np.where(inside, height, 0.0), np.where(inside, bright, 0.0)


def normal_map(height, inside, strength):
    """Tangent normals from the height, slopes taken on the disc and turned back onto the curved ground near the edge."""
    gy, gx = np.gradient(height)
    size = height.shape[0]
    gx *= size * strength
    gy *= -size * strength
    nx, ny, nz = -gx, -gy, np.ones_like(gx)
    length = np.sqrt(nx * nx + ny * ny + nz * nz)
    nx, ny, nz = nx / length, ny / length, nz / length
    rgb = np.stack([nx * 0.5 + 0.5, ny * 0.5 + 0.5, nz * 0.5 + 0.5], axis=-1)
    return rgb


def pad_outside(values, inside):
    """Fill the corners outside the disc with the nearest value on the disc, so slopes taken across the edge and the
    blurred smaller copies the engine makes of the texture see no cliff or black there."""
    from scipy import ndimage
    _, (rows, cols) = ndimage.distance_transform_edt(~inside, return_indices=True)
    return values[rows, cols]


def to_srgb(linear):
    linear = np.clip(linear, 0.0, 1.0)
    return np.where(linear <= 0.0031308, linear * 12.92, 1.055 * np.power(linear, 1.0 / 2.4) - 0.055)


def save(rgb, path):
    # Dithered to 8 bits: gentle slopes and shading would otherwise round into flat terraces with hard steps between.
    dither = np.random.default_rng(7).uniform(-0.5, 0.5, rgb.shape[:2])[..., None]
    Image.fromarray(np.clip(np.clip(rgb, 0.0, 1.0) * 255.0 + 0.5 + dither, 0.0, 255.0).astype(np.uint8), "RGB").save(path)
    print("wrote", path)


def make_lesser(random, points, inside):
    # Small, dark and battered: crater on crater, no seas, a dull brown grey; its face reads by its relief.
    height, bright = craters(random, points, inside, 2600, 0.008, 0.45, 1.6, 0.55)
    tone = 0.5 + 0.45 * waves(random, points, 10, 2.0, 40.0, 0.6) + 0.15 * waves(random, points, 10, 30.0, 120.0, 0.4) + bright
    albedo = np.clip(tone, 0.25, 1.2)[..., None] * np.array([0.62, 0.55, 0.48])
    albedo[~inside] = 0.0
    return albedo, height, 2.2


def make_greater(random, points, inside):
    # Larger and pale: grey-white highlands, dark lava seas lying in a few old round basins that ran together, their shores
    # ragged and soft, their darkness uneven; young rayed craters splashed over both.
    x, y, z = points
    height, bright = craters(random, points, inside, 4200, 0.004, 0.32, 1.75, 0.35, rays=5)
    # The basins: a few groups of old round hollows that overlapped and ran together, the ground bent by slow warping
    # before their edges are measured, so no shore stays round; lava filled them to an uneven depth.
    warp = [0.3 * waves(random, points, 10, 2.0, 9.0, 0.6) for _ in range(3)]
    wx, wy, wz = x + warp[0], y + warp[1], z + warp[2]
    length = np.sqrt(wx * wx + wy * wy + wz * wz) + 1e-9
    wx, wy, wz = wx / length, wy / length, wz / length
    ragged = 0.18 * waves(random, points, 14, 8.0, 50.0, 0.5) + 0.08 * waves(random, points, 14, 50.0, 200.0, 0.4)
    open_ground = np.ones_like(x)
    for _ in range(5):
        group = random.normal(size=3)
        group[2] = abs(group[2]) * 2.0 + 0.6
        group /= np.linalg.norm(group)
        for _ in range(random.integers(2, 5)):
            centre = group + random.normal(size=3) * 0.28
            centre /= np.linalg.norm(centre)
            radius = random.uniform(0.16, 0.42)
            distance = np.arccos(np.clip(wx * centre[0] + wy * centre[1] + wz * centre[2], -1.0, 1.0))
            edge = distance / radius + ragged
            inside_basin = np.clip((1.15 - edge) / 0.6, 0.0, 1.0)
            open_ground *= 1.0 - inside_basin * inside_basin * (3.0 - 2.0 * inside_basin)
    fill = 1.0 - open_ground
    # Lava ran out past the basins in tongues and bays.
    fill = np.maximum(fill, 0.7 * np.clip((waves(random, points, 10, 3.0, 25.0, 0.5) - 0.3) / 0.12, 0.0, 1.0) * np.clip(fill * 3.0, 0.0, 1.0))
    sea = np.clip(fill, 0.0, 1.0)
    sea = sea * sea * (3.0 - 2.0 * sea)
    # Darker and lighter flows within each sea, lava of different ages: smooth at every scale, so no part of a sea is flat
    # and no two basins meet in a step.
    flows = 0.7 * waves(random, points, 24, 3.0, 20.0, 0.35) + 0.3 * waves(random, points, 64, 20.0, 120.0, 0.3)
    # The seas flooded the old ground: their old craters half drowned, the young ones on top still sharp.
    height = height * (1.0 - 0.5 * sea) - 0.006 * sea
    grain = waves(random, points, 12, 6.0, 90.0, 0.5)
    fine = waves(random, points, 10, 60.0, 240.0, 0.3)
    highland = 0.78 + 0.1 * grain + 0.06 * fine + 1.6 * bright
    mare = 0.38 + 0.55 * flows + 0.12 * grain + 0.05 * fine + 1.1 * bright
    tone = highland * (1.0 - sea) + mare * sea
    tint = np.array([0.93, 0.92, 0.94]) * (1.0 - sea[..., None]) + np.array([0.84, 0.85, 0.9]) * sea[..., None]
    albedo = np.clip(tone, 0.2, 1.3)[..., None] * tint
    albedo[~inside] = 0.0
    return albedo, height, 1.6


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else "."
    os.makedirs(out, exist_ok=True)
    x, y, z, inside = sphere_points(SIZE)
    points = (x, y, z)
    for name, maker, seed in (("Lesser", make_lesser, 1931), ("Greater", make_greater, 2417)):
        random = np.random.default_rng(seed)
        albedo, height, strength = maker(random, points, inside)
        albedo = albedo / max(albedo[inside].max(), 1e-6) * 0.95
        save(to_srgb(pad_outside(albedo, inside)), os.path.join(out, "T_AedirMoon%s_Albedo.png" % name))
        save(normal_map(pad_outside(height, inside), inside, strength), os.path.join(out, "T_AedirMoon%s_Normal.png" % name))


if __name__ == "__main__":
    main()

# blender -b --python make_braies.py -- body.json out_folder preview_prefix [skeleton.json|-] [trousers]
# With "trousers" it makes the wool trousers worn over them instead, the same way: down to the ankles, the shins wound
# round with bands, the cloth roomy over the thigh and bunched over the knee and the ankle.
# Makes the linen braies every body wears under all else, from the body itself: short, roomy drawers gathered on an
# elastic waistband tied with a drawstring at the front, the legs ending a hand's breadth down the thigh in a turned hem.
# Nothing is fitted from another model, so there is nothing to stretch out of shape: the cloth is lofted round the body.
# - The body (exported with AedirImportModels -ExportBody=) is cut across at every height; the cloth goes round the outer
#   hull of each cut, ROOM off it: the seat above the crotch, each leg below it, the two legs meeting under the crotch
#   along a gusset seam.
# - The waistband is gathered into GATHERS folds that die out below it; the legs narrow to a hem drawn in round the thigh.
# - The braies as cut are let fall onto the body in a cloth simulation, held by the band and the hems: the linen settles
#   into the cleft and under the seat, sags and folds where it is slack, and lies on the body instead of standing round
#   it as a shell. The stitching and the wear are laid on the cut, so they stay where they were sewn.
# - The top and the hems are turned over inside, so the openings show the cloth's thickness, not a paper edge.
# - Weights come from the skin under each point, smoothed over the cloth; the drawstring follows the pelvis.
# - The linen's colour, normal and masks are drawn here as a tiling weave (T_MedievalBraies_A/N/RMF.png).
# - For the braies' worn linen (M_AedirLinen, maps by linen_textures.py) it writes what the material reads of the cut: a
#   second UV set with each point's distance from its nearest stitching and how far along it, and a vertex colour of
#   where the cloth is worn, stained and bent, and of the frayed strip that hangs under each hem's fold. The bow's loops
#   and ends are a section of their own (MedievalBraiesCord), made cloth by AedirImportModels -CordCloth=, simulated on a
#   narrow strip down the middle of each (MedievalBraiesCordProxy).
import bpy, sys, json, math, random, os
from mathutils import Vector, Matrix
from mathutils.bvhtree import BVHTree
import numpy as np

argv = sys.argv[sys.argv.index("--") + 1:]
BODY, OUTDIR, PREVIEW = os.path.abspath(argv[0]), os.path.abspath(argv[1]), os.path.abspath(argv[2])
SKELETON = argv[3] if len(argv) > 3 and argv[3] != "-" else None
NAME = "MedievalBraies"
os.makedirs(OUTDIR, exist_ok=True)

WAIST_ABOVE_PELVIS = 12.0  # cm the top of the waistband stands over the pelvis bone: on the waist, not low on the hips
BAND_CM = 3.2              # how tall the waistband is
HEM_INNER_CM = 11.0        # the hem lies this far under the crotch on the inside of the leg (a third of the way to the knee)
HEM_OUTER_CM = 9.0         # and this far on the outside, the leg opening rising to the side
WAIST_ROOM = 1.0           # cm the elastic stands off the skin
SEAT_ROOM = 2.5            # round the hips and the seat as cut: the drape below lays the slack onto the body
SEAT_ROOM_FRONT = 1.4      # and over the belly and the groin, closer: slack there hangs as a tent over the crotch
SEAT_FOLLOW = 0.6          # how far the seat follows the body's hollows (the cleft, the small of the back) rather than
                           # bridging them like a drum: 0 bridged, 1 drawn into them
SEAT_FOLLOW_DEG = 7.0      # the skin within this angle either side of a point's way out holds the cloth up there
LEG_ROOM_TOP, LEG_ROOM_HEM = 2.4, 0.5   # the legs roomy at the top, narrowing to the hem more than the thigh does: the
                                        # hem drawn in round the thigh, never flared out like a swimmer's shorts
INNER_ROOM, INNER_ROOM_HEM = 1.1, 0.6   # the inside of a leg keeps closer, where the thighs meet, and closer still at the hem
CROTCH_SAG = 1.2           # cm the gusset hangs under the body
EVEN_COLUMNS = 1.0         # how far down the leg the columns are spread evenly round it (0 each keeps its top point's way)
GUSSET_QUICK = 0.6         # how much sooner the inside of a leg leaves the gusset for the thigh (0 as soon as the outside)
GATHERS = 26               # folds the waistband draws the cloth into
GATHER_CM = 1.0            # how deep they are just under the band
GATHER_FADE_CM = 7.0       # and how far down they die out
LEG_FOLD_CM = 0.45         # soft folds down the legs, deepest at the hem
K = 26                     # points round each half of the seat
M = 9                      # spans along the gusset between front and back
ROW_CM = 1.2               # rows of the seat this far apart
LEG_ROWS = 14
TILE_CM = 44.0             # the weave repeats every this many centimetres: further than any one view of the cloth
LINING_CM = 0.14           # the cloth's thickness: its inside is a second face this far in, the weave on it too
WEIGHT_ROUNDS = 2          # rounds the skin's weights are smoothed over the cloth: few, so the cloth over the groin moves
                           # as the skin under it does when the thigh swings up, not dragged back by the pelvis round it
INFLUENCES = 8             # bones each point follows, as many as the skin under it: fewer and the leg runs ahead of it
LEG_SKIN_FROM_CM, LEG_SKIN_CM = 2.0, 4.0   # from this far under the crotch the legs take the skin's own weights, fully
                                          # this much lower: the hem goes with the thigh as the hip bends, never into it
FRAY_CM, FRAY_OUT_CM = 0.7, 0.12   # the frayed strip under the hem's fold, and how far it leans out
HEM_STITCH_CM = 1.0        # the turned hem is sewn down this far over its fold
HEM_LIP_IN_CM = 0.2        # the turned-up lip inside the hem lies this far in from it: the hem sits close round the thigh
BAND_STITCH_CM = 0.3       # the casing the elastic runs in is sewn this far under the band
CORD_PROXY_CM = 1.2         # how wide the strip the bow's cord is simulated on is
END_KNOT_CM = 0.5           # how thick the knot tied at each end of the bow's cord is
SEAM_REACH_CM = 4.0        # the seam distance written for the material is held at this, further off
# The cloth as cut is then let fall onto the body as linen does: held by the band, it settles under its own weight against
# the skin for DRAPE_FRAMES frames of a cloth simulation, drawn in a little as worn linen is (DRAPE_SHRINK of its size),
# so it lies into the cleft and under the seat, sags where it is slack and folds where it is gathered, rather than
# standing round the body as a shell. The stitching and the wear stay where they were cut.
DRAPE_FRAMES = 90
DRAPE_SHRINK = 0.02        # how much the linen draws in on the body (0 none)
DRAPE_MASS = 0.15          # kg each point of the cloth weighs in the simulation
DRAPE_STRETCH = 20.0       # how stiffly the linen resists stretching and squashing
DRAPE_SHEAR = 8.0
DRAPE_BEND = 0.5           # how stiffly it bends: low, so it folds rather than holding a curve
DRAPE_SKIN_CM = 0.35       # how near the skin it may settle
DRAPE_CLEAR_CM = 0.3       # and after it no point is left nearer than this, so no skin shows through the folds
DRAPE_FRICTION = 8.0       # how much the skin holds it where it lies
DRAPE_SOFTEN = 1           # rounds the settled folds are softened in, so they are broad and rounded as linen's are, not
                           # the simulation's small ripples
TROUSERS = len(argv) > 4 and argv[4] == "trousers"
WOOL = (74, 63, 52)       # the trousers' wool; the braies are undyed linen
LINEN = (201, 189, 163)
if TROUSERS:
    NAME = "MedievalTrousers"
    WAIST_ABOVE_PELVIS, BAND_CM = 14.0, 4.0
    GATHERS, GATHER_CM = 16, 0.4
    SEAT_ROOM, LEG_ROOM_TOP = 1.7, 3.2
    SEAT_FOLLOW, INNER_ROOM, CROTCH_SAG = 0.0, 1.6, 2.2
    DRAPE_FRAMES = 0   # the trousers keep the shape they are cut to, over the bands
    LEG_ROWS = 34
    LEG_FOLD_CM = 0.5
    WEIGHT_ROUNDS, INFLUENCES = 10, 4   # the trousers as they were weighted: roomy, they stand clear of the leg
ANKLE_ABOVE_CM = 6.0      # the trousers end this far over the ankle joint, into the bands
BAND_FROM_KNEE_CM = 9.0   # the shin bands wind up to this far under the knee
BAND_WIDTH_CM, BAND_PITCH_CM = 4.2, 3.0
random.seed(7)

d = json.load(open(BODY))
names = [b["name"] for b in d["bones"]]
idx = {n: i for i, n in enumerate(names)}
FLIP = lambda v: Vector((v[0], -v[1], v[2]))
def bone_pos(n):
    return FLIP(d["bones"][idx[n]]["m"][12:15])
allowed = {b["name"] for b in json.load(open(SKELETON))["bones"]} if SKELETON else set(names)
def kept_of(i):
    while i >= 0 and names[i] not in allowed:
        i = d["bones"][i]["parent"]
    return i
KEPT = [kept_of(i) for i in range(len(names))]
verts = [FLIP(v[:3]) for v in d["verts"]]
weights = []
for v in d["verts"]:
    w = {}
    rest = v[3:]
    for i in range(0, len(rest), 2):
        b = KEPT[rest[i]]
        w[b] = w.get(b, 0) + rest[i + 1]
    weights.append(w)
top = [max(w, key=w.get) for w in weights]
tris = [tuple(d["tris"][i:i + 3]) for i in range(0, len(d["tris"]), 3)]
def under(i, root):
    while i >= 0:
        if names[i] == root:
            return True
        i = d["bones"][i]["parent"]
    return False
ARMS = {i for i in range(len(names)) if under(i, "clavicle_l") or under(i, "clavicle_r")}
# The trunk and the legs only: the arms hang beside the hips at these heights and are no part of what is clothed.
body_tris = [t for t in tris if not any(top[k] in ARMS for k in t)]

pelvis = bone_pos("pelvis")
thigh_l, thigh_r = bone_pos("thigh_l"), bone_pos("thigh_r")
knee_z = (bone_pos("calf_l").z + bone_pos("calf_r").z) * 0.5
MID_X = (thigh_l.x + thigh_r.x) * 0.5
LEFT_SIGN = 1.0 if thigh_l.x > MID_X else -1.0
FRONT = Vector((0, -1, 0))   # the body faces -Y here

def section(z, side=0):
    """Where the skin crosses the height z, as flat points; side -1/1 keeps one leg's (by which side of the middle)."""
    pts = []
    for t in body_tris:
        a, b, c = verts[t[0]], verts[t[1]], verts[t[2]]
        ps = []
        for p, q in ((a, b), (b, c), (c, a)):
            if (p.z - z) * (q.z - z) < 0:
                s = (z - p.z) / (q.z - p.z)
                ps.append(Vector((p.x + (q.x - p.x) * s, p.y + (q.y - p.y) * s)))
        for p in ps:
            if side == 0 or (p.x - MID_X) * side * LEFT_SIGN > 0:
                pts.append(p)
    return pts

def hull(pts):
    pts = sorted(set((round(p.x, 3), round(p.y, 3)) for p in pts))
    if len(pts) < 3:
        return [Vector(p) for p in pts]
    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])
    lower, upper = [], []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return [Vector(p) for p in lower[:-1] + upper[:-1]]

def centre(h):
    return sum(h, Vector((0, 0))) / max(len(h), 1)

def ray_hull(h, c, way):
    """How far from c the hull's edge is along way."""
    best = 0.0
    for i in range(len(h)):
        p, q = h[i], h[(i + 1) % len(h)]
        e = q - p
        den = way.x * (-e.y) - way.y * (-e.x)
        if abs(den) < 1e-9:
            continue
        rel = p - c
        t = (rel.x * (-e.y) - rel.y * (-e.x)) / den
        s = (way.x * rel.y - way.y * rel.x) / den
        if t > 0 and -1e-6 <= s <= 1 + 1e-6:
            best = max(best, t)
    return best

# ---- the crotch: the lowest of the trunk's own skin in the middle between the legs (the thighs may touch lower down).
PELVIS_BONES = {idx["pelvis"]} | ({idx["spine_01"]} if "spine_01" in idx else set())
mid_low = [v.z for i, v in enumerate(verts) if abs(v.x - MID_X) < 1.2 and knee_z < v.z < pelvis.z and top[i] in PELVIS_BONES]
crotch_z = min(mid_low) if mid_low else pelvis.z - 10.0
waist_z = pelvis.z + WAIST_ABOVE_PELVIS
print("[braies] pelvis %.1f, crotch %.1f, waist %.1f, knee %.1f" % (pelvis.z, crotch_z, waist_z, knee_z))

# The way round each half of the seat, from the back to the front by the outside: angles in the flat, measured with the
# front at 0 and the left side at +90 (or -90 for the right half).
def seat_way(k, half):
    a = math.pi - math.pi * k / K   # pi at the back, 0 at the front
    side = LEFT_SIGN * half
    return Vector((math.sin(a) * side, -math.cos(a)))

seat_cache = {}
def seat_hull(z):
    key = round(z, 2)
    if key not in seat_cache:
        h = hull(section(z))
        seat_cache[key] = (h, centre(h))
    return seat_cache[key]

def leg_hull(z, half):
    h = hull(section(z, half))
    return h, centre(h)

def gather(z, arc_share):
    # Under the waistband the elastic draws the cloth into folds that die out lower down.
    below = waist_z - BAND_CM - z
    if below < 0:
        return 0.0
    return GATHER_CM * math.exp(-below / GATHER_FADE_CM) * (0.5 + 0.5 * math.cos(2 * math.pi * GATHERS * arc_share))

def seat_room(z):
    if z > waist_z - BAND_CM:
        # The band itself, rounded across its height like rolled elastic under the cloth.
        s = (waist_z - z) / BAND_CM
        return WAIST_ROOM + 0.35 * math.sin(math.pi * min(max(s, 0.0), 1.0))
    s = min(max((waist_z - BAND_CM - z) / 6.0, 0.0), 1.0)
    return WAIST_ROOM + (SEAT_ROOM - WAIST_ROOM) * (s * s * (3 - 2 * s))

section_cache = {}
def seat_skin(z):
    key = round(z, 2)
    if key not in section_cache:
        section_cache[key] = np.array([(p.x, p.y) for p in section(z)]).reshape(-1, 2)
    return section_cache[key]

def follow_reach(z, c, way, r_hull):
    """How far out the skin itself reaches near the way (the hull bridges the hollows; this goes into them)."""
    skin = seat_skin(z) - np.array((c.x, c.y))
    if len(skin) == 0:
        return r_hull
    dist = np.linalg.norm(skin, axis=1)
    along = skin @ np.array((way.x, way.y))
    near = along > dist * math.cos(math.radians(SEAT_FOLLOW_DEG))
    if not near.any():
        return r_hull
    return min(float(along[near].max()), r_hull)

def front_share(z, way):
    # How much of the closer front room a point of the seat takes: none on the band, all of it at the front middle under
    # it, easing round to none at the sides.
    if TROUSERS or z > waist_z - BAND_CM:
        return 0.0
    under = min(max((waist_z - BAND_CM - z) / 6.0, 0.0), 1.0)
    ahead = min(max(-way.y / 0.8, 0.0), 1.0)
    return under * ahead * ahead

def seat_point(z, k, half):
    h, c = seat_hull(z)
    way = seat_way(k, half)
    r = ray_hull(h, c, way)
    # Under the band the cloth goes some way into the hollows it would otherwise bridge.
    below = min(max((waist_z - BAND_CM - z) / 4.0, 0.0), 1.0)
    # Only behind, into the cleft of the seat: at the front the cloth bridges the groin flat, where following the skin
    # notched the front of the crotch seam.
    behind = min(max((way.y + 0.2) / 0.5, 0.0), 1.0)
    if SEAT_FOLLOW > 0 and below > 0 and behind > 0:
        r += (follow_reach(z, c, way, r) - r) * SEAT_FOLLOW * below * behind
    arc = (k / K) * 0.5 + (0.5 if half > 0 else 0.0)
    out = c + way * (r + seat_room(z) - (SEAT_ROOM - SEAT_ROOM_FRONT) * front_share(z, way) + gather(z, arc))
    return Vector((out.x, out.y, z))

# ---- rows: the turned-over top, the band and the seat down to the crotch, then the two legs.
rows = []
# The top edge rolls over to the inside: the inner lip first (hidden inside, against the skin), then the fold.
rows.append(("lip", waist_z - 1.4))
rows.append(("roll", waist_z + 0.35))
zz = waist_z
while zz > crotch_z + 0.6:
    rows.append(("seat", zz))
    zz -= ROW_CM if zz < waist_z - BAND_CM else BAND_CM / 4.0
rows.append(("seat", crotch_z + 0.6))

pts = []
uvs_of = {}
faces = []
ring_ids = []
for kind, z in rows:
    ids = []
    for half in (1, -1):
        for k in range(K + 1):
            if half == -1 and (k == 0 or k == K):
                continue  # the back and the front middle are shared by both halves
            p = seat_point(z, k, half)
            if kind == "lip":
                p = seat_point(waist_z - 1.4, k, half)
                c = seat_hull(waist_z - 1.4)[1]
                flat = Vector((p.x - c.x, p.y - c.y))
                flat.length = max(flat.length - seat_room(waist_z - 1.4) - 0.1 + 0.25, 0.1)
                p = Vector((c.x + flat.x, c.y + flat.y, waist_z - 1.4))
            elif kind == "roll":
                p = seat_point(waist_z, k, half)
                c = seat_hull(waist_z)[1]
                flat = Vector((p.x - c.x, p.y - c.y))
                flat.length -= 0.35
                p = Vector((c.x + flat.x, c.y + flat.y, waist_z + 0.35))
            ids.append(len(pts))
            pts.append(p)
    ring_ids.append(ids)
# Order each ring back -> left -> front -> right -> back: the left half went 0..K, the right K-1..1 must run front to back.
def ordered(ids):
    left = ids[:K + 1]
    right = ids[K + 1:]          # k = 1..K-1 of the right half, back to front
    return left + list(reversed(right))
ring_ids = [ordered(r) for r in ring_ids]
N = 2 * K
for a, b in zip(ring_ids, ring_ids[1:]):
    for i in range(N):
        faces.append((a[i], a[(i + 1) % N], b[(i + 1) % N], b[i]))

# ---- the legs. The top row of each is the seat's bottom row half (the outside) and the gusset (the inside), shared by both.
bottom = ring_ids[-1]
back_id, front_id = bottom[0], bottom[K]
back_p, front_p = pts[back_id], pts[front_id]
# The gusset runs under the crotch from the front middle to the back middle, hanging CROTCH_SAG under the skin there.
def body_bottom(y):
    best = crotch_z
    for i_, v in enumerate(verts):
        # The trunk's own skin only: where the thighs touch lower down their skin meets in the middle too, and the gusset
        # followed it down between them, a pouch hanging 8 cm under the crotch that read as something in the braies.
        if top[i_] in PELVIS_BONES and abs(v.x - MID_X) < 1.5 and abs(v.y - y) < 1.5 and knee_z < v.z < pelvis.z and v.z < best + 3:
            best = min(best, v.z) if v.z > crotch_z - 6 else best
    return best
gusset = []
for m in range(1, M):
    s = m / M
    y = front_p.y + (back_p.y - front_p.y) * s
    # The sag eases in from the front and the back seams (a plain sine, not its root, which dropped it at once and
    # pinched a knot where the gusset meets the front seam).
    z = min(front_p.z + (back_p.z - front_p.z) * s, body_bottom(y)) - CROTCH_SAG * math.sin(math.pi * s)
    gusset.append(len(pts))
    pts.append(Vector((MID_X, y, z)))

ankle_z = (bone_pos("foot_l").z + bone_pos("foot_r").z) * 0.5
def hem_z(outer_share):
    if TROUSERS:
        return ankle_z + ANKLE_ABOVE_CM
    return crotch_z - HEM_INNER_CM + (HEM_INNER_CM - HEM_OUTER_CM) * outer_share

def trouser_room(z, inward):
    # Roomy over the thigh, closer at the knee, close on the shin under the bands.
    shin_top = knee_z - BAND_FROM_KNEE_CM
    if z > knee_z:
        s_ = (crotch_z - z) / max(crotch_z - knee_z, 1.0)
        out = LEG_ROOM_TOP + 0.4 * math.sin(math.pi * min(max(s_, 0.0), 1.0))
    elif z > shin_top:
        s_ = (knee_z - z) / max(BAND_FROM_KNEE_CM, 1.0)
        out = LEG_ROOM_TOP - 0.4 - (LEG_ROOM_TOP - 1.3) * s_
    else:
        out = 0.9
    return out * (1 - inward) + min(out, INNER_ROOM) * inward

def trouser_fold(z, arc, half):
    # Bunched over the knee and where the bands take the cloth in.
    knee = math.exp(-((z - knee_z) / 5.0) ** 2)
    shin = math.exp(-((z - (knee_z - BAND_FROM_KNEE_CM)) / 3.0) ** 2)
    return (0.25 + 0.7 * knee + 0.6 * shin) * LEG_FOLD_CM * (0.6 * math.sin(2 * math.pi * 6 * arc + half + z * 0.15) + 0.4 * math.sin(2 * math.pi * 3 * arc + 2.1 * half - z * 0.07))

legs = {}
hem_rows = {}
hem_extra = {}   # the hem's turned-over fold, its lip inside and the frayed strip: each by the hem point it hangs from
fray_ends = set()
for half in (1, -1):
    # The top ring: back middle, the outside of this half to the front middle, then the gusset back.
    left = half == 1
    outside = bottom[:K + 1] if left else [bottom[0]] + list(reversed(bottom[K:]))
    top_ring = outside + gusset
    tops = [pts[i].copy() for i in top_ring]
    L = len(top_ring)
    inner_dir = Vector((-LEFT_SIGN * half, 0))
    prev = top_ring
    leg_rings = [top_ring]
    # The columns' ways round the leg. Seen from the leg's middle the top ring's points crowd together where the leg meets
    # the gusset at the front, and a column per point down the leg drew them into one hard crease from the crotch to the
    # hem, a tube between the legs; lower down they are spread evenly round the leg by their share of the top ring's length.
    c0 = leg_hull(min(tp.z for tp in tops), half)[1]
    angles = []
    for tp in tops:
        ang = math.atan2(tp.y - c0.y, tp.x - c0.x)
        if angles:
            while ang - angles[-1] > math.pi:
                ang -= 2 * math.pi
            while ang - angles[-1] < -math.pi:
                ang += 2 * math.pi
        angles.append(ang)
    sweep = 2 * math.pi if angles[-1] > angles[0] else -2 * math.pi
    lengths = [0.0]
    for j in range(1, L + 1):
        ta, tb = tops[j - 1], tops[j % L]
        lengths.append(lengths[-1] + math.hypot(tb.x - ta.x, tb.y - ta.y))
    even_angles = [angles[0] + sweep * lengths[j] / lengths[-1] for j in range(L)]
    for r in range(1, LEG_ROWS + 1):
        t = r / LEG_ROWS
        ids = []
        for j in range(L):
            # How far round the outside this column is (0 at the inside of the leg, 1 at its outer side).
            if j <= K:
                outer = math.sin(math.pi * j / K)
            else:
                outer = 0.0
            zt = tops[j].z + (hem_z(outer) - tops[j].z) * t
            h, c = leg_hull(zt, half)
            # The way out from the middle of the leg this column goes: the top ring's point seen from the leg's middle
            # there, so the columns run straight down the leg.
            flat_top = Vector((tops[j].x, tops[j].y))
            way = (flat_top - c)
            if way.length < 1e-6:
                way = inner_dir.copy()
            way.normalize()
            even = 0.0 if TROUSERS else EVEN_COLUMNS * min(t / 0.35, 1.0)
            if even > 0.0:
                ang = math.atan2(way.y, way.x)
                turn = (even_angles[j] - ang + math.pi) % (2 * math.pi) - math.pi
                ang += turn * even
                way = Vector((math.cos(ang), math.sin(ang)))
            rr = ray_hull(h, c, way)
            inward = max(way.dot(inner_dir), 0.0)
            arc = j / L
            if TROUSERS:
                room = trouser_room(zt, inward)
                fold = trouser_fold(zt, arc, half)
            else:
                room = (LEG_ROOM_TOP + (LEG_ROOM_HEM - LEG_ROOM_TOP) * t) * (1 - inward) + (INNER_ROOM + (INNER_ROOM_HEM - INNER_ROOM) * t) * inward
                fold = LEG_FOLD_CM * t * (0.6 * math.sin(2 * math.pi * 7 * arc + half) + 0.4 * math.sin(2 * math.pi * 3 * arc + 2.1 * half))
            target = c + way * (rr + room + fold)
            # Down from the gusset and the seat it comes round onto the leg over the first rows; on the inside of the leg
            # sooner, so the gusset does not hang on down between the thighs as a fin.
            w = min(t / (0.12 if TROUSERS else 0.45 * (1.0 - GUSSET_QUICK * inward)), 1.0)
            w = w * w * (3 - 2 * w)
            flat = Vector((tops[j].x, tops[j].y)) * (1 - w) + target * w
            p = Vector((flat.x, flat.y, zt))
            # The two legs never cross the middle into each other.
            if (p.x - MID_X) * LEFT_SIGN * half < 0.35:
                p.x = MID_X + 0.35 * LEFT_SIGN * half
            ids.append(len(pts))
            pts.append(p)
        leg_rings.append(ids)
    # The hem turns up inside: a fold a little out from the last row, then the lip back up inside.
    last = leg_rings[-1]
    fold_ids, lip_ids = [], []
    for j, i in enumerate(last):
        p = pts[i]
        h, c = leg_hull(p.z, half)
        way = Vector((p.x - c.x, p.y - c.y))
        way.normalize()
        fold_ids.append(len(pts))
        pts.append(Vector((p.x + way.x * 0.25, p.y + way.y * 0.25, p.z - 0.45)))
        lip_ids.append(len(pts))
        pts.append(Vector((p.x - way.x * HEM_LIP_IN_CM, p.y - way.y * HEM_LIP_IN_CM, p.z + 1.3)))
    leg_rings += [fold_ids, lip_ids]
    for a, b in zip(leg_rings, leg_rings[1:]):
        for j in range(L):
            jj = (j + 1) % L
            if left:
                faces.append((a[j], a[jj], b[jj], b[j]))
            else:
                faces.append((a[jj], a[j], b[j], b[jj]))
    legs[half] = leg_rings
    hem_rows[half] = [pts[i].copy() for i in last]
    for j, i in enumerate(last):
        hem_extra[fold_ids[j]] = i
        hem_extra[lip_ids[j]] = i
    # The braies' hem frays: a narrow strip hangs on from the fold, the material showing only loose threads of it.
    if not TROUSERS:
        fringe_ids = []
        for j, i in enumerate(fold_ids):
            p = pts[i]
            h, c = leg_hull(p.z, half)
            way = Vector((p.x - c.x, p.y - c.y))
            way.normalize()
            fringe_ids.append(len(pts))
            hem_extra[len(pts)] = last[j]
            pts.append(Vector((p.x + way.x * FRAY_OUT_CM, p.y + way.y * FRAY_OUT_CM, p.z - FRAY_CM)))
        fray_ends.update(fringe_ids)
        for j in range(L):
            jj = (j + 1) % L
            if left:
                faces.append((fold_ids[j], fold_ids[jj], fringe_ids[jj], fringe_ids[j]))
            else:
                faces.append((fold_ids[jj], fold_ids[j], fringe_ids[j], fringe_ids[jj]))
    # The shins wound round with bands from the ankle up, each turn lying half over the one under it.
    if TROUSERS:
        z0, z1 = hem_z(0) - 2.0, knee_z - BAND_FROM_KNEE_CM
        turns = (z1 - z0) / BAND_PITCH_CM
        steps = int(turns * 20)
        edge_lo, edge_hi = [], []
        for i in range(steps + 1):
            a = 2 * math.pi * turns * i / steps * half
            zc = z0 + (z1 - z0) * i / steps
            for dz, store in ((-BAND_WIDTH_CM * 0.5, edge_lo), (BAND_WIDTH_CM * 0.5, edge_hi)):
                zb = zc + dz
                h, c = leg_hull(zb, half)
                way = Vector((math.sin(a), -math.cos(a)))
                rr = ray_hull(h, c, way)
                # Each turn stands over the cloth and over the turn under it, its lower edge tucked in.
                lift = 1.25 + (0.2 if dz > 0 else -0.05)
                store.append(len(pts))
                pts.append(Vector((c.x + way.x * (rr + lift), c.y + way.y * (rr + lift), zb)))
        for i in range(steps):
            faces.append((edge_lo[i], edge_lo[i + 1], edge_hi[i + 1], edge_hi[i]))

# ---- the cloth as a mesh, with its weave laid round it.
me = bpy.data.meshes.new(NAME)
me.from_pydata([tuple(p) for p in pts], [], faces)
me.validate()
me.update()
bpy.ops.wm.read_factory_settings(use_empty=True)
me = bpy.data.meshes.new(NAME)
me.from_pydata([tuple(p) for p in pts], [], faces)
me.update()
# Which points end the frayed strip under the hem, kept through the smoothing, the inside and the join.
fray_attr = me.attributes.new("fray", "FLOAT", "POINT")
for i in fray_ends:
    fray_attr.data[i].value = 1.0
obj = bpy.data.objects.new(NAME, me)
bpy.context.scene.collection.objects.link(obj)
import bmesh
bm = bmesh.new()
bm.from_mesh(me)
bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
# Outward: the most of the cloth faces away from the body's middle.
out_votes = 0
for f in bm.faces:
    c = f.calc_center_median()
    out_votes += 1 if f.normal.dot(Vector((c.x - MID_X, c.y - pelvis.y, 0))) > 0 else -1
if out_votes < 0:
    for f in bm.faces:
        f.normal_flip()
uv = bm.loops.layers.uv.new("UVMap")
for f in bm.faces:
    for loop in f.loops:
        v = loop.vert.co
        # Round the body by the way out from the middle of the seat (or the leg), up by height: a tiling weave needs no
        # unwrapping, only to run on across the seams.
        ang = math.atan2(v.x - MID_X, -(v.y - pelvis.y))
        loop[uv].uv = (ang * 30.0 / TILE_CM, v.z / TILE_CM)
# Seams where the angle wraps round at the back: the far side of a face across the wrap is taken a turn on.
for f in bm.faces:
    us = [loop[uv].uv.x for loop in f.loops]
    if max(us) - min(us) > (math.pi * 30.0 / TILE_CM):
        for loop in f.loops:
            if loop[uv].uv.x < 0:
                loop[uv].uv.x += 2 * math.pi * 30.0 / TILE_CM
bm.to_mesh(me)
bm.free()
for poly in me.polygons:
    poly.use_smooth = True
# A little softening, the folds kept.
sm = obj.modifiers.new("Soft", "SMOOTH")
sm.factor, sm.iterations = 0.35, 2
bpy.context.view_layer.objects.active = obj
obj.select_set(True)
bpy.ops.object.modifier_apply(modifier="Soft")
# ---- the drape: the cloth as cut let fall onto the body, held by its band, the simulation in metres as its weights and
# stiffnesses are. The hem's turned-over fold, lip and frayed strip are left out of it.
cut_co = [v.co.copy() for v in me.vertices]
if DRAPE_FRAMES > 0:
    drape_skin = bpy.data.meshes.new("DrapeSkin")
    drape_skin.from_pydata([tuple(v) for v in verts], [], body_tris)
    drape_skin.update()
    skin_obj = bpy.data.objects.new("DrapeSkin", drape_skin)
    bpy.context.scene.collection.objects.link(skin_obj)
    skin_obj.scale = (0.01, 0.01, 0.01)
    skin_obj.modifiers.new("Collision", "COLLISION")
    skin_obj.collision.thickness_outer = DRAPE_SKIN_CM * 0.01
    skin_obj.collision.cloth_friction = DRAPE_FRICTION
    drape_me = bpy.data.meshes.new("Drape")
    drape_me.from_pydata([tuple(c) for c in cut_co], [], [tuple(poly.vertices) for poly in me.polygons if not any(k in hem_extra for k in poly.vertices)])
    drape_me.update()
    drape_obj = bpy.data.objects.new("Drape", drape_me)
    bpy.context.scene.collection.objects.link(drape_obj)
    drape_obj.scale = (0.01, 0.01, 0.01)
    held = drape_obj.vertex_groups.new(name="Held")
    # Held: the band, and the turned hem, sewn double and holding its round.
    held.add([i for i, c in enumerate(cut_co) if c.z > waist_z - BAND_CM - 0.3 or i in hem_extra or i in hem_extra.values()], 1.0, "REPLACE")
    cloth = drape_obj.modifiers.new("Cloth", "CLOTH")
    cs = cloth.settings
    cs.quality = 8
    cs.mass = DRAPE_MASS
    cs.tension_stiffness = cs.compression_stiffness = DRAPE_STRETCH
    cs.shear_stiffness = DRAPE_SHEAR
    cs.bending_stiffness = DRAPE_BEND
    cs.air_damping = 2.0
    cs.shrink_min = DRAPE_SHRINK
    cs.vertex_group_mass = "Held"
    cc = cloth.collision_settings
    cc.distance_min = DRAPE_SKIN_CM * 0.01
    cc.collision_quality = 4
    cc.use_self_collision = False
    cloth.point_cache.frame_start, cloth.point_cache.frame_end = 1, DRAPE_FRAMES
    scn_ = bpy.context.scene
    scn_.frame_start, scn_.frame_end = 1, DRAPE_FRAMES
    for frame in range(1, DRAPE_FRAMES + 1):
        scn_.frame_set(frame)
    settled = drape_obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh()
    draped = [v.co.copy() for v in settled.vertices]
    held_ids = {i for i, c in enumerate(cut_co) if c.z > waist_z - BAND_CM - 0.3 or i in hem_extra or i in hem_extra.values()}
    near = [set() for _ in draped]
    for e in drape_me.edges:
        a, b = e.vertices
        near[a].add(b)
        near[b].add(a)
    for _ in range(DRAPE_SOFTEN):
        draped = [c if i in held_ids or not near[i] else c * 0.5 + sum((draped[j] for j in near[i]), Vector()) * (0.5 / len(near[i])) for i, c in enumerate(draped)]
    skin_tree = BVHTree.FromPolygons([tuple(v) for v in verts], body_tris)
    lifted = 0
    for i, c in enumerate(draped):
        # The band stays as gathered; the hem's turned-up lip inside is lifted too, so no skin shows through it when the
        # leg bends.
        if cut_co[i].z > waist_z - BAND_CM - 0.3:
            continue
        loc, normal, _, _ = skin_tree.find_nearest(c)
        if loc is not None and (c - loc).dot(normal) < DRAPE_CLEAR_CM:
            draped[i] = loc + normal * DRAPE_CLEAR_CM
            lifted += 1
    print("[braies] draped: %d points lifted off the skin" % lifted)
    moved = sorted((draped[i] - cut_co[i]).length for i in range(len(cut_co)))
    sags = sorted(cut_co[i].z - draped[i].z for i in range(len(cut_co)))
    print("[braies] draped: moved middle %.2f, one in ten over %.2f, most %.2f cm; sagged most %.2f cm" % (
        moved[len(moved) // 2], moved[len(moved) * 9 // 10], moved[-1], sags[-1]))
    for i, v in enumerate(me.vertices):
        v.co = draped[i]
    me.update()
    drape_obj.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh_clear()
    for o in (drape_obj, skin_obj):
        bpy.data.objects.remove(o, do_unlink=True)
# The inside: the whole cloth again, a thickness in and facing the body, so a look into a leg or under the band finds
# cloth and not the back of a face.
bm = bmesh.new()
bm.from_mesh(me)
bm.normal_update()
outer_verts = list(bm.verts)
outer_normals = {v: v.normal.copy() for v in outer_verts}
dup = bmesh.ops.duplicate(bm, geom=list(bm.verts) + list(bm.edges) + list(bm.faces))
vmap = dup["vert_map"]
inner_faces = [g for g in dup["geom"] if isinstance(g, bmesh.types.BMFace)]
for v in outer_verts:
    vmap[v].co = v.co - outer_normals[v] * LINING_CM
bmesh.ops.reverse_faces(bm, faces=inner_faces)
bm.to_mesh(me)
bm.free()
for poly in me.polygons:
    poly.use_smooth = True
mat = bpy.data.materials.new(NAME)
me.materials.append(mat)
print("[braies] cloth: %d points, %d faces, its inside too" % (len(me.vertices), len(me.polygons)))

# ---- the drawstring, tied in a bow at the front of the band.
knot = seat_point(waist_z - BAND_CM * 0.5, K, 1)
knot = knot + Vector((0, -0.45, 0))
def string(points, radius=0.32):
    cu = bpy.data.curves.new("String", "CURVE")
    cu.dimensions = "3D"
    cu.bevel_depth = radius
    cu.bevel_resolution = 2
    cu.use_fill_caps = True
    sp = cu.splines.new("POLY")
    sp.points.add(len(points) - 1)
    for i, p in enumerate(points):
        sp.points[i].co = (p.x, p.y, p.z, 1.0)
    o = bpy.data.objects.new("String", cu)
    bpy.context.scene.collection.objects.link(o)
    return o
pieces = []
cord_lines = []
BOW = 0.95 if TROUSERS else 1.0
if TROUSERS:
    # The cord runs round the waist over the band and comes out at the front to the knot.
    cord_z = waist_z - BAND_CM * 0.5
    ring = []
    for half, ks in ((1, range(K, -1, -1)), (-1, range(1, K + 1))):
        for k in ks:
            p = seat_point(cord_z, k, half)
            c = seat_hull(cord_z)[1]
            flat = Vector((p.x - c.x, p.y - c.y))
            flat.length += 0.38
            ring.append(Vector((c.x + flat.x, c.y + flat.y, cord_z + 0.25 * math.sin(k * 0.9))))
    ring.append(ring[0].copy())
    pieces.append(string(ring, 0.42))
for side in (1, -1):
    loop = [knot + Vector((side * 4.2 * BOW * math.sin(math.pi * s) * (0.6 + 0.4 * s), -0.45 * math.sin(math.pi * s) - 0.05, BOW * (2.2 * math.sin(2 * math.pi * s) * 0.6 + 0.4 * s))) for s in [i / 14 for i in range(15)]]
    pieces.append(string(loop, 0.32 * (1.05 if TROUSERS else 1.0)))
    tail = [knot + Vector((side * (0.6 + 1.4 * s) + side * 0.6 * math.sin(3 * s), -0.4 - 0.25 * s, -9.0 * BOW * s)) for s in [i / 12 for i in range(13)]]
    pieces.append(string(tail, 0.32 * (1.05 if TROUSERS else 1.0)))
    # Each end tied off in a small knot so it does not fray: a rounded lump just short of the cut, a little longer than wide.
    way = (tail[-1] - tail[-2]).normalized()
    end_knot = bpy.data.meshes.new("StringEnd")
    bme = bmesh.new()
    bmesh.ops.create_uvsphere(bme, u_segments=8, v_segments=6, radius=END_KNOT_CM)
    bmesh.ops.scale(bme, vec=(1.0, 1.0, 1.35), verts=bme.verts)
    bmesh.ops.rotate(bme, cent=Vector(), matrix=Vector((0.0, 0.0, 1.0)).rotation_difference(way).to_matrix(), verts=bme.verts)
    bmesh.ops.translate(bme, vec=tail[-1] - way * END_KNOT_CM * 0.6, verts=bme.verts)
    bme.to_mesh(end_knot)
    bme.free()
    eo = bpy.data.objects.new("StringEnd", end_knot)
    bpy.context.scene.collection.objects.link(eo)
    # The strip the cord is simulated on runs on a little past the end, so the knot at it follows whole strip faces.
    cord_lines += [loop, tail + [tail[-1] + way * END_KNOT_CM * 1.2]]
knot_mesh = bpy.data.meshes.new("Knot")
bmk = bmesh.new()
bmesh.ops.create_uvsphere(bmk, u_segments=10, v_segments=6, radius=0.75 * (0.9 if TROUSERS else 1.0))
bmesh.ops.scale(bmk, vec=(1.1, 0.7, 0.8), verts=bmk.verts)
bmesh.ops.translate(bmk, vec=knot, verts=bmk.verts)
bmk.to_mesh(knot_mesh)
bmk.free()
ko = bpy.data.objects.new("Knot", knot_mesh)
bpy.context.scene.collection.objects.link(ko)
bpy.ops.object.select_all(action="DESELECT")
for o in pieces:
    o.select_set(True)
bpy.context.view_layer.objects.active = pieces[0]
bpy.ops.object.convert(target="MESH")
string_objs = [o for o in bpy.context.scene.objects if o.name.startswith("String")] + [ko]
string_count = 0
for o in string_objs:
    string_count += len(o.data.vertices)
# The braies' bow loops and ends are a section of their own, the game's cloth: the knot and the band stay as skinned.
cord_mat = None if TROUSERS else bpy.data.materials.new(NAME + "Cord")
bpy.ops.object.select_all(action="DESELECT")
for o in string_objs:
    o.select_set(True)
    o.data.materials.clear()
    o.data.materials.append(cord_mat if cord_mat and o is not ko else mat)
    for poly in o.data.polygons:
        poly.use_smooth = True
    # The string is laid on the band as the weave lies: a strip of it along its length.
    if not o.data.uv_layers:
        o.data.uv_layers.new(name="UVMap")
    for poly in o.data.polygons:
        for li in poly.loop_indices:
            co = o.data.vertices[o.data.loops[li].vertex_index].co
            o.data.uv_layers[0].data[li].uv = (co.x * 0.2, co.z * 0.2)
# What the cord's cloth is simulated on: a narrow strip down the middle of each loop and end, facing forward, which the
# round cord drawn follows; a round cord simulated itself folds flat.
if cord_mat:
    proxy_mat = bpy.data.materials.new(NAME + "CordProxy")
    pm = bpy.data.meshes.new("CordProxy")
    bmp = bmesh.new()
    for line in cord_lines:
        prev = None
        for i, p in enumerate(line):
            t = (line[min(i + 1, len(line) - 1)] - line[max(i - 1, 0)]).normalized()
            across = t.cross(Vector((0.0, -1.0, 0.0)))
            if across.length < 1e-4:
                across = Vector((1.0, 0.0, 0.0))
            across.normalize()
            pair = (bmp.verts.new(p - across * CORD_PROXY_CM * 0.5), bmp.verts.new(p + across * CORD_PROXY_CM * 0.5))
            if prev:
                bmp.faces.new((prev[0], prev[1], pair[1], pair[0]))
            prev = pair
    bmp.to_mesh(pm)
    bmp.free()
    pm.materials.append(proxy_mat)
    po = bpy.data.objects.new("CordProxy", pm)
    bpy.context.scene.collection.objects.link(po)
    po.data.uv_layers.new(name="UVMap")
    po.select_set(True)
    string_objs.append(po)
cloth_count = len(me.vertices)
# Where each point of the cloth (its inside a copy of the outside, after it) was cut, before the drape.
def cut_of(i):
    return cut_co[i % len(cut_co)]
obj.select_set(True)
bpy.context.view_layer.objects.active = obj
bpy.ops.object.join()
me = obj.data
print("[braies] with the drawstring: %d points" % len(me.vertices))

# ---- what the material reads of the cut, for the braies: the seams and where the cloth is worn, stained and bent.
# Second UVs: how far each point lies from its nearest line of stitching (cm, signed, held at SEAM_REACH_CM) and how far
# along that line it is (cm), so the stitches come out crisp and evenly spaced at any size the faces are.
# Colour: red where it is worn pale (the seat, the hems, the inner thighs, the band's edge), green where it is stained
# (sat on, and yellowed under the band at the front), blue where it bends into wrinkles (the crotch, the groin, under the
# seat, under the band), alpha down the frayed strip under the hems.
def hash3(x, y, z):
    h = math.sin(x * 127.1 + y * 311.7 + z * 74.7) * 43758.5453
    return h - math.floor(h)
def value_noise(p, cell):
    q = p / cell
    x0, y0, z0 = math.floor(q.x), math.floor(q.y), math.floor(q.z)
    tx, ty, tz = q.x - x0, q.y - y0, q.z - z0
    tx, ty, tz = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty), tz * tz * (3 - 2 * tz)
    acc = 0.0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                w = (tx if dx else 1 - tx) * (ty if dy else 1 - ty) * (tz if dz else 1 - tz)
                acc += w * hash3(x0 + dx, y0 + dy, z0 + dz)
    return acc
if not TROUSERS:
    # Each leg's middle line, from the crotch down to the hem, to measure round the leg by.
    leg_axis = {}
    for half in (1, -1):
        hem = hem_rows[half]
        hz = sum(p.z for p in hem) / len(hem)
        c_top = leg_hull(crotch_z - 0.5, half)[1]
        c_hem = leg_hull(hz + 0.5, half)[1]
        leg_axis[half] = (crotch_z - 0.5, c_top, hz + 0.5, c_hem)
    def leg_of(p):
        return 1 if (p.x - MID_X) * LEFT_SIGN > 0 else -1
    def leg_centre(p, half):
        z0, c0, z1, c1 = leg_axis[half]
        s = min(max((p.z - z0) / (z1 - z0), 0.0), 1.2)
        return c0 + (c1 - c0) * s
    def leg_angle(p, half):
        # Round the leg from its inside (0) by way of the front (+), in radians, and how far out from its middle.
        c = leg_centre(p, half)
        f = Vector((p.x - c.x, p.y - c.y))
        inner = Vector((-LEFT_SIGN * half, 0.0))
        front = Vector((0.0, -1.0))
        return math.atan2(f.dot(front), f.dot(inner)), max(f.length, 1.0)
    def hem_under(p, half):
        # The hem's own height at this point's way round the leg.
        a, _ = leg_angle(p, half)
        best, bz = 1e9, p.z
        for q in hem_rows[half]:
            d = abs(math.remainder(leg_angle(q, half)[0] - a, 2 * math.pi))
            if d < best:
                best, bz = d, q.z
        return bz
    band_low = waist_z - BAND_CM
    seat_c = seat_hull(crotch_z + 8.0)[1]
    def seams_of(p):
        # The nearest stitching: the casing under the band, the middle seam front and back and under the crotch, and on
        # the legs the inside seam and the turned hem.
        cands = []
        ang_seat = math.atan2(p.x - seat_c.x, -(p.y - seat_c.y))
        cands.append((p.z - (band_low - BAND_STITCH_CM), ang_seat * 17.0))
        on_leg = p.z < crotch_z + 0.6 and abs(p.x - MID_X) > 1.2
        if not on_leg:
            # Along the middle seam: round from the front over the crotch to the back, by the angle about a point above it.
            cands.append((p.x - MID_X, math.atan2(p.y - pelvis.y, crotch_z + 10.0 - p.z) * 12.0))
        else:
            half = leg_of(p)
            a, r = leg_angle(p, half)
            hem_cand = (p.z - (hem_under(p, half) + HEM_STITCH_CM), a * r)
            # The fold and the frayed strip under it go by the hem alone: their threads hang along it.
            if p.z < hem_under(p, half) + 0.2:
                return max(min(hem_cand[0], SEAM_REACH_CM), -SEAM_REACH_CM), hem_cand[1]
            cands.append((a * r, p.z))
            cands.append(hem_cand)
        d, along = min(cands, key=lambda e: abs(e[0]))
        return max(min(d, SEAM_REACH_CM), -SEAM_REACH_CM), along
    def looks_of(p):
        back = max(min((p.y - pelvis.y) / 8.0, 1.0), 0.0)
        front = max(min(-(p.y - pelvis.y) / 8.0, 1.0), 0.0)
        across = p.x - MID_X
        on_leg = p.z < crotch_z + 0.6 and abs(across) > 1.2
        n1 = value_noise(p, 5.0)
        n2 = value_noise(p + Vector((17.0, 3.0, 9.0)), 2.2)
        # Worn: sat on, rubbed between the thighs, the hems and the band's edge.
        wear = 0.85 * back * math.exp(-((p.z - (crotch_z + 5.0)) / 6.5) ** 2) * math.exp(-(across / 10.0) ** 2)
        if on_leg:
            half = leg_of(p)
            a, r = leg_angle(p, half)
            wear += 0.9 * math.exp(-max(p.z - hem_under(p, half), 0.0) / 2.2)
            wear += 0.45 * math.exp(-(a / 0.9) ** 2) * math.exp(-((p.z - (crotch_z - 3.0)) / 4.0) ** 2)
        wear += 0.5 * math.exp(-max(waist_z - p.z, 0.0) / 0.9)
        wear *= 0.75 + 0.5 * n1
        # Stained: earth where it is sat on, yellowed at the front under the band, and a few faint marks anywhere.
        stain = 0.8 * back * math.exp(-((p.z - (crotch_z + 2.5)) / 4.5) ** 2) * math.exp(-(across / 8.0) ** 2)
        stain += 0.45 * front * math.exp(-((p.z - (band_low - 5.0)) / 4.0) ** 2) * math.exp(-(across / 6.0) ** 2)
        stain += 0.35 * front * math.exp(-((p.z - (crotch_z + 1.0)) / 3.0) ** 2) * math.exp(-(across / 5.0) ** 2)
        stain = stain * (0.4 + 1.2 * n2) + 0.5 * max(value_noise(p + Vector((5.0, 11.0, 2.0)), 7.0) - 0.72, 0.0) / 0.28
        # Bent: under the crotch, the groin's creases running down and in, under the seat and under the band.
        bend = math.exp(-((p.z - crotch_z) / 3.0) ** 2) * math.exp(-(across / 7.0) ** 2)
        groin = (p.z - crotch_z) - 0.9 * (abs(across) - 3.0)
        bend += 0.8 * front * math.exp(-(groin / 2.5) ** 2) * (1.0 if crotch_z - 2.0 < p.z < crotch_z + 12.0 else 0.0)
        bend += 0.7 * back * math.exp(-((p.z - (crotch_z + 0.5)) / 2.2) ** 2)
        bend += 0.6 * math.exp(-max(band_low - p.z, 0.0) / 3.0) * (1.0 if p.z < band_low + 0.2 else 0.0)
        bend *= 0.7 + 0.6 * n1
        return min(max(wear, 0.0), 1.0), min(max(stain, 0.0), 1.0), min(max(bend, 0.0), 1.0)
    seam_uv = me.uv_layers.new(name="Seams")
    col = me.color_attributes.new("Look", "FLOAT_COLOR", "POINT")
    fray_vals = me.attributes["fray"].data
    point_seam, point_look = {}, {}
    for v in me.vertices:
        i = v.index
        if i >= cloth_count:
            point_seam[i] = (SEAM_REACH_CM, 0.0)
            point_look[i] = (0.15, 0.0, 0.0)
        else:
            point_seam[i] = seams_of(cut_of(i))
            point_look[i] = looks_of(cut_of(i))
        w, s, b = point_look[i]
        col.data[i].color = (w, s, b, fray_vals[i].value)
    for loop in me.loops:
        seam_uv.data[loop.index].uv = point_seam[loop.vertex_index]
    me.color_attributes.active_color = col
    looks = [point_look[i] for i in range(cloth_count)]
    seam_near = sum(1 for i in range(cloth_count) if abs(point_seam[i][0]) < 0.6)
    print("[braies] looks: worn %.2f, stained %.2f, bent %.2f on average; %d of %d points within 0.6 cm of a seam, %d frayed ends" % (
        sum(l[0] for l in looks) / len(looks), sum(l[1] for l in looks) / len(looks), sum(l[2] for l in looks) / len(looks), seam_near, cloth_count, sum(1 for i in range(cloth_count) if fray_vals[i].value > 0.5)))

# ---- weights: the skin's under each point, smoothed over the cloth; the drawstring on the pelvis alone.
body_bm = bmesh.new()
for v in verts:
    body_bm.verts.new(v)
body_bm.verts.ensure_lookup_table()
keep = [t for t in body_tris]
for t in keep:
    try:
        body_bm.faces.new([body_bm.verts[k] for k in t])
    except ValueError:
        pass
body_bm.faces.ensure_lookup_table()
body_bm.faces.index_update()
body_bm.verts.index_update()
body_bm.normal_update()
print("[braies] the skin to weigh by: %d points, %d faces" % (len(body_bm.verts), len(body_bm.faces)))
face_tris = [tuple(v.index for v in f.verts) for f in body_bm.faces]
tree = BVHTree.FromBMesh(body_bm)
def weigh(v):
    loc, _, face, _ = tree.find_nearest(v)
    a, b, c = (verts[k] for k in face_tris[face])
    v0, v1, v2 = b - a, c - a, loc - a
    d00, d01, d11, d20, d21 = v0.dot(v0), v0.dot(v1), v1.dot(v1), v2.dot(v0), v2.dot(v1)
    den = d00 * d11 - d01 * d01
    wb = (d11 * d20 - d01 * d21) / den if den > 1e-9 else 1.0 / 3.0
    wc = (d00 * d21 - d01 * d20) / den if den > 1e-9 else 1.0 / 3.0
    shares = (max(1.0 - wb - wc, 0.0), max(wb, 0.0), max(wc, 0.0))
    total = {}
    for k, f in zip(face_tris[face], shares):
        for bone, w in weights[k].items():
            if bone not in ARMS:
                total[bone] = total.get(bone, 0) + w * f
    s = sum(total.values()) or 1.0
    return {bone: w / s for bone, w in total.items()} if total else {idx["pelvis"]: 1.0}
co = [v.co.copy() for v in me.vertices]
# The drawstring and the cord go as the band under them does: by the skin there, the trunk's bones only, so the cord round
# the waist stays on the band as the body bends instead of standing off it on the pelvis alone.
TRUNK = {idx[n] for n in ("pelvis", "spine_01", "spine_02", "spine_03") if n in idx}
def weigh_trunk(v):
    w = {b: x for b, x in weigh(v).items() if b in TRUNK}
    t = sum(w.values())
    return {b: x / t for b, x in w.items()} if t > 0 else {idx["pelvis"]: 1.0}
raw = [weigh(co[i]) if i < cloth_count else weigh_trunk(co[i]) for i in range(len(co))]
nbrs = [set() for _ in co]
for e in me.edges:
    a, b = e.vertices
    nbrs[a].add(b)
    nbrs[b].add(a)
skin_raw = list(raw)
for r in range(WEIGHT_ROUNDS):
    nxt = []
    for i, w in enumerate(raw):
        if i >= cloth_count or not nbrs[i]:
            nxt.append(w)
            continue
        mix = {b: x * 0.5 for b, x in w.items()}
        share = 0.5 / len(nbrs[i])
        for j in nbrs[i]:
            for b, x in raw[j].items():
                mix[b] = mix.get(b, 0) + x * share
        nxt.append(mix)
    raw = nxt
if not TROUSERS:
    for i in range(cloth_count):
        own = min(max((crotch_z - LEG_SKIN_FROM_CM - cut_of(i).z) / LEG_SKIN_CM, 0.0), 1.0)
        if own > 0.0:
            mix = {b: x * (1.0 - own) for b, x in raw[i].items()}
            for b, x in skin_raw[i].items():
                mix[b] = mix.get(b, 0.0) + x * own
            raw[i] = mix

arm_data = bpy.data.armatures.new("Armature")
arm_obj = bpy.data.objects.new("Armature", arm_data)
bpy.context.scene.collection.objects.link(arm_obj)
bpy.context.view_layer.objects.active = arm_obj
bpy.ops.object.mode_set(mode="EDIT")
ebs = {}
for bi, b in enumerate(d["bones"]):
    if KEPT[bi] != bi:
        continue
    m = b["m"]
    pos = FLIP(m[12:15])
    x, y, z = FLIP(m[0:3]), -FLIP(m[4:7]), FLIP(m[8:11])
    eb = arm_data.edit_bones.new(b["name"])
    eb.head = pos
    eb.tail = pos + y * 5.0
    ebs[bi] = (eb, x, y, z, pos)
    if b["parent"] >= 0:
        eb.parent = ebs[KEPT[b["parent"]]][0]
for eb, x, y, z, pos in ebs.values():
    eb.matrix = Matrix(((x[0], y[0], z[0], pos[0]), (x[1], y[1], z[1], pos[1]), (x[2], y[2], z[2], pos[2]), (0, 0, 0, 1)))
    eb.length = 5.0
bpy.ops.object.mode_set(mode="OBJECT")
groups = {}
for i in range(len(co)):
    best = sorted(raw[i].items(), key=lambda e: -e[1])[:INFLUENCES]
    tot = sum(w for _, w in best)
    for b, w in best:
        if w / tot > 0.02:
            g = groups.get(b)
            if g is None:
                g = groups[b] = obj.vertex_groups.new(name=names[b])
            g.add([i], w / tot, "REPLACE")
print("[braies] weighted to %d bones" % len(groups))
obj.parent = arm_obj
mod = obj.modifiers.new("Armature", "ARMATURE")
mod.object = arm_obj

# How far the cloth stands off the skin, all round the seat and the legs.
gaps = []
for i in range(cloth_count):
    loc, normal, _, dist = tree.find_nearest(co[i])
    if loc is not None and co[i].z < waist_z - BAND_CM:
        gaps.append((co[i] - loc).dot(normal))
gaps.sort()
if gaps:
    print("[braies] off the skin: least %.1f, one in ten under %.1f, middle %.1f, most %.1f cm" % (gaps[0], gaps[len(gaps) // 10], gaps[len(gaps) // 2], gaps[-1]))

bpy.ops.object.select_all(action="DESELECT")
arm_obj.select_set(True)
obj.select_set(True)
bpy.context.view_layer.objects.active = arm_obj
bpy.context.scene.unit_settings.system = "METRIC"
bpy.context.scene.unit_settings.scale_length = 0.01
out_fbx = os.path.join(OUTDIR, "SK_%s.fbx" % NAME)
bpy.ops.export_scene.fbx(filepath=out_fbx, use_selection=True, object_types={"ARMATURE", "MESH"}, global_scale=1.0, apply_unit_scale=True, apply_scale_options="FBX_SCALE_NONE", axis_forward="-Y", axis_up="Z", bake_space_transform=False, use_mesh_modifiers=False, mesh_smooth_type="FACE", add_leaf_bones=False, primary_bone_axis="Y", secondary_bone_axis="X", use_armature_deform_only=False, armature_nodetype="NULL", bake_anim=False, colors_type="LINEAR")
print("[braies] wrote %s" % out_fbx)

# ---- the linen: a plain weave of slubbed thread, the warp and the weft over and under each other.
S = 2048
THREADS = 288
yy, xx = np.mgrid[0:S, 0:S].astype(np.float64) / S
rng = np.random.default_rng(11)
def tile_noise(cells, amp):
    g = rng.standard_normal((cells, cells))
    gx = np.fft.fft2(g)
    f = np.fft.fftfreq(cells)
    fx, fy = np.meshgrid(f, f)
    gx *= np.exp(-(fx ** 2 + fy ** 2) * 60)
    small = np.real(np.fft.ifft2(gx))
    small = (small - small.mean()) / (small.std() + 1e-9)
    # Read between the cells smoothly, wrapping round, so no square of the grid shows.
    fx_, fy_ = xx * cells, yy * cells
    x0, y0 = np.floor(fx_).astype(int), np.floor(fy_).astype(int)
    tx, ty = fx_ - x0, fy_ - y0
    tx, ty = tx * tx * (3 - 2 * tx), ty * ty * (3 - 2 * ty)
    x0, y0 = x0 % cells, y0 % cells
    x1, y1 = (x0 + 1) % cells, (y0 + 1) % cells
    top_ = small[y0, x0] * (1 - tx) + small[y0, x1] * tx
    bot_ = small[y1, x0] * (1 - tx) + small[y1, x1] * tx
    return (top_ * (1 - ty) + bot_ * ty) * amp
warp_slub = np.repeat(rng.standard_normal(THREADS) * 0.18, S // THREADS + 1)[:S]
weft_slub = np.repeat(rng.standard_normal(THREADS) * 0.18, S // THREADS + 1)[:S]
u = xx * THREADS
v = yy * THREADS
cell_u = np.floor(u).astype(int)
cell_v = np.floor(v).astype(int)
over = ((cell_u + cell_v) % 2 == 0)
warp = np.clip(np.cos(np.pi * (u - np.floor(u) - 0.5)), 0, 1) ** 0.6 * (1 + warp_slub[(xx[0] * S).astype(int)][None, :])
weft = np.clip(np.cos(np.pi * (v - np.floor(v) - 0.5)), 0, 1) ** 0.6 * (1 + weft_slub[(yy[:, 0] * S).astype(int)][:, None])
height = np.where(over, warp * 0.6 + weft * 0.4, weft * 0.6 + warp * 0.4) + tile_noise(128, 0.05)
height = np.nan_to_num(height)
height = (height - height.min()) / (height.max() - height.min())
tone = 1.0 + tile_noise(64, 0.022) + tile_noise(24, 0.012) + (height - 0.5) * 0.16
base = np.array(WOOL if TROUSERS else LINEN, dtype=np.float64)
albedo = np.clip(base[None, None, :] * tone[..., None], 0, 255).astype(np.uint8)
gy, gx = np.gradient(height * 3.0)
nx, ny = -gx * 4, gy * 4      # the green way down, as the engine reads a normal
nz = np.ones_like(nx)
ln = np.sqrt(nx ** 2 + ny ** 2 + nz ** 2)
normal = np.stack([(nx / ln * 0.5 + 0.5) * 255, (ny / ln * 0.5 + 0.5) * 255, (nz / ln * 0.5 + 0.5) * 255], -1).astype(np.uint8)
rough = np.clip(222 + (0.5 - height) * 30 + tile_noise(64, 5), 0, 255)
masks = np.stack([rough, np.zeros_like(rough), np.zeros_like(rough)], -1).astype(np.uint8)
def save(arr, name):
    # Written straight out as a PNG: eight bits a channel, the rows top first.
    import zlib, struct
    raw = b"".join(bytes([0]) + arr[r].astype(np.uint8).tobytes() for r in range(arr.shape[0]))
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
    png = bytes([137, 80, 78, 71, 13, 10, 26, 10]) + chunk(b"IHDR", struct.pack(">IIBBBBB", arr.shape[1], arr.shape[0], 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")
    open(os.path.join(OUTDIR, name + ".png"), "wb").write(png)
    print("[braies] %s: mean %s" % (name, arr.reshape(-1, 3).mean(0)))
save(albedo, "T_%s_A" % NAME)
save(normal, "T_%s_N" % NAME)
save(masks, "T_%s_RMF" % NAME)
print("[braies] the weave drawn")

# ---- preview: the braies on the body, front, side, back and aslant.
bme = bpy.data.meshes.new("Body")
bme.from_pydata([tuple(v) for v in verts], [], tris)
bme.update()
bo = bpy.data.objects.new("Body", bme)
bpy.context.scene.collection.objects.link(bo)
scn = bpy.context.scene
scn.render.engine = "BLENDER_WORKBENCH"
scn.render.resolution_x, scn.render.resolution_y = (560, 900) if TROUSERS else (700, 700)
focus = Vector((0, 0, (waist_z + ankle_z) * 0.5 if TROUSERS else (waist_z + crotch_z) * 0.5 - 4))
# The crotch close from the front and aslant too, where a seam or a fold that is wrong shows first.
crotch_focus = Vector((MID_X, 0, crotch_z - 2))
views = [("front", (0, -1, 0.05), focus, None), ("side", (1, 0, 0.05), focus, None), ("back", (0, 1, 0.05), focus, None),
         ("aslant", (0.7, -0.7, 0.3), focus, None), ("under", (0.3, -0.4, -0.85), focus, None)]
if not TROUSERS:
    views += [("crotch", (0, -1, 0.1), crotch_focus, 24), ("crotch_aslant", (0.5, -0.85, 0.15), crotch_focus, 24)]
for name, direction, at, scale in views:
    cam = bpy.data.cameras.new(name)
    cam.type = "ORTHO"
    cam.ortho_scale = scale or (112 if TROUSERS else 62)
    o = bpy.data.objects.new(name, cam)
    scn.collection.objects.link(o)
    dd = Vector(direction).normalized()
    o.location = at + dd * 400
    o.rotation_euler = (-dd).to_track_quat("-Z", "Y").to_euler()
    cam.clip_end = 2000
    scn.camera = o
    scn.render.filepath = PREVIEW + "_" + name + ".png"
    bpy.ops.render.render(write_still=True)
print("[braies] done")

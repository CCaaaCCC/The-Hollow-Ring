#!/usr/bin/env python3
"""Asset definitions for tools/gothic_assets.py (Stylized Gothic Dark Fantasy).

Every builder returns a fully populated Model; the CLI in gothic_assets.py
writes it out and validates it.  Coordinates are final game units.
"""

import math
import random

import numpy as np

from gothic_core import (BONE, Model, PI, R, S, T, box, cone, cube_sphere,
                           cylinder, extrude, flipped, lathe, merge, mirrored,
                           normalize, place, sd_box, sd_capsule, sd_ellipsoid,
                           sd_sphere, smax, smin, smoothstep, sphere,
                           surface_nets, torus, tube, xform)
from gothic_core import EMBER, GOLD, LEATHER, RUNE_CYAN, SOUL_CYAN, STEEL
from gothic_core import STEEL_DARK, STONE_DARK, STONE_LIGHT, VOID, BLADE
from gothic_core import CLOTH_RED, STONE


# --------------------------------------------------------------------------
# helpers
# --------------------------------------------------------------------------

def fit_bounds(model, lo, hi, max_aniso=0.06):
    """Scale + translate every chunk so the bbox lands on the target box.

    The scale is uniform unless the authored proportions are off by more than
    max_aniso, in which case a per-axis correction (bounded by max_aniso) is
    applied so the runtime offsets (charge orb, float height) stay valid.
    """
    pts = np.concatenate([c.verts for chunks in model.chunks.values() for c in chunks])
    cur_lo = pts.min(axis=0)
    cur_hi = pts.max(axis=0)
    cur = cur_hi - cur_lo
    tgt = np.asarray(hi, dtype=float) - np.asarray(lo, dtype=float)
    uniform = float(np.mean(tgt / np.maximum(cur, 1e-9)))
    scale = np.full(3, uniform)
    for i in range(3):
        ratio = float(tgt[i] / max(cur[i], 1e-9)) / uniform
        if abs(ratio - 1.0) > max_aniso:
            ratio = 1.0 + math.copysign(max_aniso, ratio - 1.0)
        scale[i] = uniform * ratio
    m = np.eye(4)
    m[0, 0], m[1, 1], m[2, 2] = scale
    m[3, :3] = np.asarray(lo, dtype=float) - cur_lo * scale
    model.transform(m)
    return scale


def arc_points(radius, y, z, a0, a1, steps, tilt=0.0):
    """Points on a circle around +Y in the XZ plane (angle 0 = -Z front)."""
    pts = []
    for i in range(steps + 1):
        a = a0 + (a1 - a0) * i / steps
        pts.append((radius * math.sin(a), y + tilt * math.cos(a), z - radius * math.cos(a)))
    return pts


# --------------------------------------------------------------------------
# S0.5 - project owned gothic skull (single material, faces -Z)
# --------------------------------------------------------------------------

SKULL_LO = (-3.096, 0.0, -3.825)
SKULL_HI = (3.096, 6.921, 5.135)


def axis(segments):
    """Non uniform grid axis from (lo, hi, step) segments."""
    pts = []
    for lo, hi, step in segments:
        n = max(1, int(round((hi - lo) / step)))
        seg = np.linspace(lo, hi, n + 1)
        pts.extend(seg if not pts else seg[1:])
    return np.array(pts)


def _skull_sdf(p):
    """Signed distance field of the gothic skull (face towards -Z)."""
    # cranium dome: wide at the back, narrowing towards the brow
    d = sd_ellipsoid(p, (0.0, 4.50, 1.25), (3.05, 2.42, 3.92))
    # facial block: forehead, cheeks and the base of the maxilla
    d = smin(d, sd_ellipsoid(p, (0.0, 3.40, -1.65), (2.30, 1.80, 1.70)), 0.55)
    # brow ridge: two flattened bars, low at the nose and high at the temples
    for sx in (-1.0, 1.0):
        rot = R('z', sx * 12.0)[:3, :3] @ R('y', sx * -24.0)[:3, :3]
        d = smin(d, sd_ellipsoid(p, (sx * 1.30, 4.88, -2.72), (1.45, 0.40, 0.62),
                                 rot=rot), 0.28)
    # cheekbones: flattened wedges sweeping back to the temple
    for sx in (-1.0, 1.0):
        rot = R('y', sx * -38.0)[:3, :3]
        d = smin(d, sd_ellipsoid(p, (sx * 1.95, 3.42, -2.05), (1.10, 0.44, 0.62),
                                 rot=rot), 0.36)
    # nasal bridge
    d = smin(d, sd_capsule(p, (0.0, 4.55, -3.08), (0.0, 3.78, -3.22), 0.28), 0.26)
    # maxilla
    d = smin(d, sd_box(p, (0.0, 2.35, -2.55), (1.45, 0.80, 1.15), 0.45), 0.35)
    # mandible: ramus, body and chin
    for sx in (-1.0, 1.0):
        d = smin(d, sd_capsule(p, (sx * 2.02, 2.95, -0.65),
                               (sx * 1.88, 1.18, -1.10), 0.40), 0.35)
        d = smin(d, sd_capsule(p, (sx * 1.88, 1.18, -1.10),
                               (sx * 1.25, 0.72, -2.35), 0.40), 0.35)
        d = smin(d, sd_capsule(p, (sx * 1.25, 0.72, -2.35),
                               (0.0, 0.62, -3.10), 0.40), 0.35)
    d = smin(d, sd_ellipsoid(p, (0.0, 0.52, -3.18), (0.55, 0.40, 0.45)), 0.25)
    # eye sockets: deep bowls with a crisp rim
    for sx in (-1.0, 1.0):
        d = smax(d, -sd_ellipsoid(p, (sx * 1.22, 3.98, -3.00),
                                  (1.05, 0.95, 1.75)), 0.20)
    # nasal aperture (inverted heart)
    d = smax(d, -sd_ellipsoid(p, (0.0, 2.86, -3.30), (0.50, 0.70, 1.00)), 0.15)
    for sx in (-1.0, 1.0):
        d = smax(d, -sd_ellipsoid(p, (sx * 0.36, 3.22, -3.30),
                                  (0.36, 0.45, 1.00)), 0.15)
        # temporal fossa behind the brow
        d = smax(d, -sd_ellipsoid(p, (sx * 3.10, 3.85, -0.95),
                                  (0.75, 1.35, 1.45)), 0.50)
    # battle damage: a bite out of the dome and a split down the temple
    d = smax(d, -sd_ellipsoid(p, (2.30, 5.95, 0.35), (1.10, 0.95, 1.25)), 0.12)
    d = smax(d, -sd_capsule(p, (2.05, 5.30, -1.15), (1.35, 4.85, -2.35), 0.20), 0.10)
    # keep the mouth agape and the skull base flat
    d = smax(d, -sd_box(p, (0.0, 1.36, -2.55), (1.50, 0.14, 1.30), 0.10), 0.12)
    d = smax(d, -sd_box(p, (0.0, 1.30, 2.80), (3.40, 0.70, 3.00), 0.30), 0.50)
    return d


def _teeth(model, mat, y, z_front, half_width, count, up, arc_depth, size, skip=()):
    """Row of teeth along the dental arc, slightly uneven like an old skull."""
    for i in range(count):
        if i in skip:
            continue
        u = (i + 0.5) / count * 2.0 - 1.0          # -1 .. 1 across the row
        x = u * half_width
        zz = z_front + arc_depth * (u * u)
        yaw = math.degrees(math.atan2(u * arc_depth * 2.0, half_width))
        wobble = 0.82 + 0.36 * ((i * 37) % 7) / 6.0
        v, t = box(size[0], size[1] * wobble, size[2])
        m = R('y', -yaw) @ T(x, y, zz)
        model.add(mat, xform(m, v), t, crease=20.0)


def build_skull():
    model = Model('skull', 'skull')
    model.material('bone', BONE, 0.80, surface=15, tex='bone_detail')

    # the whole head is one watertight SDF surface; the grid is denser over
    # the face so the sockets, nasal aperture and teeth read at 0.24 scale
    xs = axis([(-3.40, -2.20, 0.42), (-2.20, 2.20, 0.36), (2.20, 3.40, 0.42)])
    ys = axis([(0.05, 2.60, 0.46), (2.60, 5.60, 0.30), (5.60, 7.10, 0.52)])
    zs = axis([(-4.05, -1.30, 0.30), (-1.30, 5.35, 0.58)])
    verts, tris, normals = surface_nets(_skull_sdf, xs, ys, zs)
    model.add('bone', verts, tris, normals=normals)

    # teeth are too fine for the grid, so they are crisp boxes on top
    _teeth(model, 'bone', 1.40, -3.56, 1.12, 9, False, 0.72, (0.25, 0.44, 0.22),
           skip=(2,))
    _teeth(model, 'bone', 0.98, -3.42, 1.02, 9, True, 0.68, (0.23, 0.40, 0.20),
           skip=(6,))

    fit_bounds(model, SKULL_LO, SKULL_HI)
    return model


def slab(grid, thickness):
    """Closed thin solid from a (rows, cols, 3) grid of points.

    Cloth and capes must be closed volumes: the game culls back faces, so a
    single sided sheet would vanish from behind.
    """
    g = np.asarray(grid, dtype=float)
    rows, cols = g.shape[0], g.shape[1]
    off = np.asarray(thickness, dtype=float)
    front = g.reshape(-1, 3)
    back = (g + off).reshape(-1, 3)
    verts = np.concatenate([front, back])
    n = rows * cols
    tris = []

    def idx(r, c, back_side=False):
        return (n if back_side else 0) + r * cols + c

    for r in range(rows - 1):
        for c in range(cols - 1):
            tris.append((idx(r, c), idx(r, c + 1), idx(r + 1, c + 1)))
            tris.append((idx(r, c), idx(r + 1, c + 1), idx(r + 1, c)))
            tris.append((idx(r, c, True), idx(r + 1, c + 1, True), idx(r, c + 1, True)))
            tris.append((idx(r, c, True), idx(r + 1, c, True), idx(r + 1, c + 1, True)))
    for c in range(cols - 1):
        for r in (0, rows - 1):
            tris.append((idx(r, c), idx(r, c + 1), idx(r, c + 1, True)))
            tris.append((idx(r, c), idx(r, c + 1, True), idx(r, c, True)))
    for r in range(rows - 1):
        for c in (0, cols - 1):
            tris.append((idx(r, c), idx(r + 1, c), idx(r + 1, c, True)))
            tris.append((idx(r, c), idx(r + 1, c, True), idx(r, c, True)))
    return verts, np.array(tris, dtype=int)


def blend_chain(axis, stops):
    """Weights that fade along a bone chain: stops = [(coord, bone), ...]."""
    def fn(pos):
        out = []
        for p in pos:
            c = float(p[axis])
            if c >= stops[0][0]:
                out.append({stops[0][1]: 1.0})
                continue
            if c <= stops[-1][0]:
                out.append({stops[-1][1]: 1.0})
                continue
            for i in range(len(stops) - 1):
                c0, b0 = stops[i]
                c1, b1 = stops[i + 1]
                if c1 <= c <= c0:
                    t = (c0 - c) / (c0 - c1)
                    out.append({b0: 1.0 - t, b1: t})
                    break
            else:
                out.append({stops[-1][1]: 1.0})
        return out
    return fn


def mirror_pose(pose):
    """Swap .L/.R and mirror the rotation / offset signs."""
    out = {}
    for key, value in pose.items():
        name, _, suffix = key.partition('#')
        if name.endswith('.L'):
            name = name[:-2] + '.R'
        elif name.endswith('.R'):
            name = name[:-2] + '.L'
        new_key = name + ('#' + suffix if suffix else '')
        if suffix:
            out[new_key] = (-value[0], value[1], value[2])
        else:
            out[new_key] = (value[0], -value[1], -value[2])
    return out


# --------------------------------------------------------------------------
# S2 - knight v2 (skinned, 25 bones, 9 clips, multi bone weights)
# --------------------------------------------------------------------------

KNIGHT_BONES = (
    ('Root', None, (0.0, 0.0, 0.0)),
    ('Hips', 'Root', (0.0, 0.98, 0.0)),
    ('Spine', 'Hips', (0.0, 1.10, 0.0)),
    ('Chest', 'Spine', (0.0, 1.26, 0.0)),
    ('Neck', 'Chest', (0.0, 1.50, 0.0)),
    ('Head', 'Neck', (0.0, 1.58, 0.0)),
    ('Shoulder.L', 'Chest', (-0.10, 1.46, 0.0)),
    ('UpperArm.L', 'Shoulder.L', (-0.25, 1.44, 0.0)),
    ('Forearm.L', 'UpperArm.L', (-0.27, 1.15, 0.0)),
    ('Hand.L', 'Forearm.L', (-0.28, 0.90, 0.0)),
    ('Shoulder.R', 'Chest', (0.10, 1.46, 0.0)),
    ('UpperArm.R', 'Shoulder.R', (0.25, 1.44, 0.0)),
    ('Forearm.R', 'UpperArm.R', (0.27, 1.15, 0.0)),
    ('Hand.R', 'Forearm.R', (0.28, 0.90, 0.0)),
    ('Thigh.L', 'Hips', (-0.11, 0.94, 0.0)),
    ('Shin.L', 'Thigh.L', (-0.115, 0.52, 0.0)),
    ('Foot.L', 'Shin.L', (-0.115, 0.10, 0.0)),
    ('Thigh.R', 'Hips', (0.11, 0.94, 0.0)),
    ('Shin.R', 'Thigh.R', (0.115, 0.52, 0.0)),
    ('Foot.R', 'Shin.R', (0.115, 0.10, 0.0)),
    ('Sword', 'Hand.R', (0.285, 0.88, 0.06)),
    ('Shield', 'Forearm.L', (-0.43, 1.05, 0.03)),
    ('Cape1', 'Chest', (0.0, 1.44, -0.17)),
    ('Cape2', 'Cape1', (0.0, 1.10, -0.22)),
    ('Cape3', 'Cape2', (0.0, 0.76, -0.25)),
)


def _knight_geometry(model):
    # ---- legs -----------------------------------------------------------
    for s, side in ((-1.0, 'L'), (1.0, 'R')):
        x = s * 0.113
        v, t = lathe([(0.086, 0.52), (0.104, 0.74), (0.112, 0.95)], 8)
        model.add('steel', xform(place((x, 0.0, 0.0)), v), t,
                  bone='Thigh.' + side, crease=50.0)
        v, t = sphere(0.094, 8, 5)
        model.add('steelDark',
                  xform(place((x, 0.52, 0.012), scale=(1.0, 0.92, 1.06)), v), t,
                  weights={'Thigh.' + side: 0.5, 'Shin.' + side: 0.5}, crease=60.0)
        v, t = lathe([(0.064, 0.10), (0.086, 0.30), (0.092, 0.52)], 8)
        model.add('steel', xform(place((x, 0.0, 0.0)), v), t,
                  bone='Shin.' + side, crease=50.0)
        v, t = box(0.118, 0.10, 0.27, 0.02)
        model.add('steelDark', xform(place((x, 0.05, 0.045)), v), t,
                  bone='Foot.' + side, crease=30.0)
        v, t = box(0.104, 0.072, 0.09, 0.016)
        model.add('steel', xform(place((x, 0.036, 0.195)), v), t,
                  bone='Foot.' + side, crease=30.0)

    # ---- hips, belt, tabard --------------------------------------------
    v, t = box(0.34, 0.19, 0.24, 0.03)
    model.add('steelDark', xform(place((0.0, 0.94, 0.0)), v), t, bone='Hips',
              crease=35.0)
    v, t = box(0.375, 0.062, 0.275, 0.012)
    model.add('leather', xform(place((0.0, 1.035, 0.0)), v), t, bone='Hips',
              crease=30.0)
    v, t = box(0.085, 0.085, 0.03, 0.008)
    model.add('gold', xform(place((0.0, 1.035, 0.142)), v), t, bone='Hips',
              crease=30.0)
    v, t = box(0.20, 0.36, 0.022)
    model.add('cloth', xform(place((0.0, 0.80, 0.128), rot=(-4.0, 0.0, 0.0)), v), t,
              bone='Hips', crease=30.0)
    for s, side in ((-1.0, 'L'), (1.0, 'R')):
        v, t = box(0.135, 0.24, 0.045, 0.012)
        model.add('steel', xform(place((s * 0.125, 0.87, 0.105),
                                       rot=(-6.0, s * 22.0, 0.0)), v), t,
                  weights={'Hips': 0.55, 'Thigh.' + side: 0.45}, crease=30.0)

    # ---- torso ----------------------------------------------------------
    v, t = lathe([(0.150, 1.02), (0.165, 1.12), (0.178, 1.24)], 10)
    model.add('steelDark', xform(place(scale=(1.0, 1.0, 0.74)), v), t, bone='Spine',
              crease=50.0)
    v, t = lathe([(0.180, 1.22), (0.220, 1.33), (0.226, 1.42), (0.172, 1.50)], 12)
    model.add('steel', xform(place(scale=(1.0, 1.0, 0.72)), v), t, bone='Chest',
              crease=50.0)
    v, t = box(0.052, 0.30, 0.022, 0.008)
    model.add('gold', xform(place((0.0, 1.345, 0.158)), v), t, bone='Chest',
              crease=30.0)
    v, t = box(0.32, 0.045, 0.022, 0.008)
    model.add('gold', xform(place((0.0, 1.235, 0.150)), v), t, bone='Chest',
              crease=30.0)
    v, t = lathe([(0.112, 1.46), (0.088, 1.54), (0.078, 1.58)], 10)
    model.add('steelDark', xform(place(scale=(1.0, 1.0, 0.92)), v), t,
              weights={'Chest': 0.5, 'Neck': 0.5}, crease=50.0)

    # ---- pauldrons and arms --------------------------------------------
    for s, side in ((-1.0, 'L'), (1.0, 'R')):
        v, t = sphere(0.145, 10, 6)
        model.add('steel', xform(place((s * 0.275, 1.455, 0.0),
                                       scale=(1.0, 0.74, 1.06)), v), t,
                  bone='Shoulder.' + side, crease=60.0)
        v, t = cone(0.052, 0.15, 5)
        model.add('steelDark', xform(place((s * 0.30, 1.535, 0.0),
                                           rot=(0.0, 0.0, -s * 24.0)), v), t,
                  bone='Shoulder.' + side, crease=30.0)
        v, t = box(0.15, 0.05, 0.20, 0.015)
        model.add('steelDark', xform(place((s * 0.305, 1.375, 0.0),
                                           rot=(0.0, 0.0, -s * 16.0)), v), t,
                  bone='UpperArm.' + side, crease=30.0)
        v, t = tube([(s * 0.250, 1.44, 0.0), (s * 0.262, 1.30, 0.0),
                     (s * 0.270, 1.15, 0.0)], [0.076, 0.070, 0.064], 8)
        model.add('steelDark', v, t, bone='UpperArm.' + side, crease=50.0)
        v, t = sphere(0.074, 8, 5)
        model.add('steel', xform(place((s * 0.270, 1.15, 0.0)), v), t,
                  weights={'UpperArm.' + side: 0.5, 'Forearm.' + side: 0.5},
                  crease=60.0)
        v, t = tube([(s * 0.270, 1.15, 0.0), (s * 0.276, 1.02, 0.0),
                     (s * 0.280, 0.90, 0.0)], [0.064, 0.070, 0.060], 8)
        model.add('steel', v, t, bone='Forearm.' + side, crease=50.0)
        v, t = box(0.100, 0.125, 0.115, 0.016)
        model.add('leather', xform(place((s * 0.283, 0.845, 0.012)), v), t,
                  bone='Hand.' + side, crease=30.0)

    # ---- helmet ---------------------------------------------------------
    v, t = lathe([(0.106, 1.52), (0.130, 1.60), (0.136, 1.67), (0.120, 1.735),
                  (0.066, 1.768), (0.0, 1.778)], 12)
    model.add('steel', xform(place(scale=(1.0, 1.0, 1.10)), v), t, bone='Head',
              crease=55.0)
    v, t = box(0.205, 0.088, 0.07, 0.014)
    model.add('steelDark', xform(place((0.0, 1.628, 0.128), rot=(8.0, 0.0, 0.0)), v),
              t, bone='Head', crease=30.0)
    v, t = box(0.172, 0.020, 0.022)
    model.add('void', xform(place((0.0, 1.648, 0.160)), v), t, bone='Head',
              crease=20.0)
    v, t = box(0.024, 0.070, 0.24, 0.008)
    model.add('steelDark', xform(place((0.0, 1.762, -0.02)), v), t, bone='Head',
              crease=30.0)
    v, t = tube([(0.0, 1.770, 0.03), (0.0, 1.752, -0.05), (0.0, 1.715, -0.15),
                 (0.0, 1.615, -0.205)], [0.030, 0.048, 0.046, 0.026], 6)
    model.add('cloth', v, t, bone='Head', crease=50.0)

    # ---- cape (closed slab, weighted along the chain) -------------------
    rows, cols = 11, 7
    grid = np.zeros((rows, cols, 3))
    for r in range(rows):
        f = r / (rows - 1.0)
        y = 1.47 - f * 0.96
        half = 0.235 + 0.075 * f
        z = -0.165 - 0.10 * f - 0.03 * math.sin(f * PI)
        for c in range(cols):
            u = (c / (cols - 1.0)) * 2.0 - 1.0
            grid[r, c] = (u * half, y, z + 0.035 * (u * u) * (1.0 - f))
    v, t = slab(grid, (0.0, 0.0, -0.022))
    model.add('cloth', v, t,
              weights=blend_chain(1, [(1.46, 'Chest'), (1.34, 'Cape1'),
                                      (1.10, 'Cape2'), (0.76, 'Cape3')]),
              crease=40.0)

    # ---- sword (right hand, blade down in the bind pose) ----------------
    v, t = cylinder(0.022, 0.022, 0.17, 6)
    model.add('leather', xform(place((0.285, 0.865, 0.06)), v), t, bone='Sword',
              crease=40.0)
    v, t = sphere(0.036, 6, 4)
    model.add('gold', xform(place((0.285, 0.965, 0.06)), v), t, bone='Sword',
              crease=50.0)
    v, t = box(0.235, 0.036, 0.052, 0.008)
    model.add('gold', xform(place((0.285, 0.772, 0.06)), v), t, bone='Sword',
              crease=30.0)
    blade = [(-0.030, 0.0), (0.030, 0.0), (0.024, -0.60), (0.0, -0.72), (-0.024, -0.60)]
    v, t = extrude(blade, 0.016)
    model.add('blade', xform(place((0.285, 0.755, 0.06)), v), t, bone='Sword',
              crease=25.0)

    # ---- shield (left forearm, facing outwards) -------------------------
    v, t = lathe([(0.0, 0.040), (0.250, 0.014), (0.282, 0.0), (0.282, -0.026),
                  (0.0, -0.026)], 12)
    model.add('steelDark', xform(place((-0.43, 1.05, 0.03), rot=(0.0, 0.0, 90.0)), v),
              t, bone='Shield', crease=35.0)
    v, t = sphere(0.062, 8, 4)
    model.add('gold', xform(place((-0.475, 1.05, 0.03), scale=(0.6, 1.0, 1.0)), v), t,
              bone='Shield', crease=50.0)
    v, t = box(0.022, 0.44, 0.05, 0.006)
    model.add('gold', xform(place((-0.462, 1.05, 0.03)), v), t, bone='Shield',
              crease=30.0)
    v, t = box(0.022, 0.05, 0.44, 0.006)
    model.add('gold', xform(place((-0.462, 1.05, 0.03)), v), t, bone='Shield',
              crease=30.0)


def _walk_pose(sign, lean=3.0, arm=22.0, knee=38.0):
    """sign = +1: the left leg is forward."""
    return {
        'Thigh.L': (-28.0 * sign, 0.0, 0.0),
        'Thigh.R': (28.0 * sign, 0.0, 0.0),
        'Shin.L': (12.0 if sign > 0 else knee, 0.0, 0.0),
        'Shin.R': (knee if sign > 0 else 12.0, 0.0, 0.0),
        'Foot.L': (-10.0 if sign > 0 else -18.0, 0.0, 0.0),
        'Foot.R': (-18.0 if sign > 0 else -10.0, 0.0, 0.0),
        'UpperArm.L': (arm * sign, 0.0, 0.0),
        'UpperArm.R': (-arm * sign, 0.0, 0.0),
        'Forearm.L': (-20.0, 0.0, 0.0),
        'Forearm.R': (-20.0, 0.0, 0.0),
        'Chest': (lean, 5.0 * sign, 0.0),
        'Head': (-2.0, -4.0 * sign, 0.0),
        'Cape1': (7.0, 0.0, 3.0 * sign),
        'Cape2': (5.0, 0.0, -4.0 * sign),
        'Cape3': (4.0, 0.0, -5.0 * sign),
        'Hips#pos': (0.0, -0.012, 0.0),
    }


def _pass_pose(rise=0.012, lean=3.0, knee=30.0):
    return {
        'Thigh.L': (0.0, 0.0, 0.0),
        'Thigh.R': (0.0, 0.0, 0.0),
        'Shin.L': (8.0, 0.0, 0.0),
        'Shin.R': (knee, 0.0, 0.0),
        'Foot.L': (-4.0, 0.0, 0.0),
        'Foot.R': (-4.0, 0.0, 0.0),
        'UpperArm.L': (0.0, 0.0, 0.0),
        'UpperArm.R': (0.0, 0.0, 0.0),
        'Forearm.L': (-20.0, 0.0, 0.0),
        'Forearm.R': (-20.0, 0.0, 0.0),
        'Chest': (lean, 0.0, 0.0),
        'Head': (-2.0, 0.0, 0.0),
        'Cape1': (6.0, 0.0, 0.0),
        'Cape2': (4.0, 0.0, 0.0),
        'Cape3': (3.0, 0.0, 0.0),
        'Hips#pos': (0.0, rise, 0.0),
    }


def _run_pose(sign):
    return {
        'Thigh.L': (-42.0 * sign, 0.0, 0.0),
        'Thigh.R': (42.0 * sign, 0.0, 0.0),
        'Shin.L': (20.0 if sign > 0 else 62.0, 0.0, 0.0),
        'Shin.R': (62.0 if sign > 0 else 20.0, 0.0, 0.0),
        'Foot.L': (-10.0 if sign > 0 else -22.0, 0.0, 0.0),
        'Foot.R': (-22.0 if sign > 0 else -10.0, 0.0, 0.0),
        'UpperArm.L': (38.0 * sign, 0.0, 0.0),
        'UpperArm.R': (-38.0 * sign, 0.0, 0.0),
        'Forearm.L': (-58.0, 0.0, 0.0),
        'Forearm.R': (-58.0, 0.0, 0.0),
        'Chest': (9.0, 7.0 * sign, 0.0),
        'Head': (-5.0, -5.0 * sign, 0.0),
        'Cape1': (20.0, 0.0, 4.0 * sign),
        'Cape2': (12.0, 0.0, -6.0 * sign),
        'Cape3': (10.0, 0.0, -8.0 * sign),
        'Hips#pos': (0.0, -0.02, 0.0),
    }


def _rest_pose():
    return {
        'Chest': (0.0, 0.0, 0.0), 'Head': (0.0, 0.0, 0.0),
        'UpperArm.L': (0.0, 0.0, 0.0), 'UpperArm.R': (0.0, 0.0, 0.0),
        'Forearm.L': (0.0, 0.0, 0.0), 'Forearm.R': (0.0, 0.0, 0.0),
        'Thigh.L': (0.0, 0.0, 0.0), 'Thigh.R': (0.0, 0.0, 0.0),
        'Shin.L': (0.0, 0.0, 0.0), 'Shin.R': (0.0, 0.0, 0.0),
        'Hips#pos': (0.0, 0.0, 0.0),
    }


def _knight_clips(model):
    rest = _rest_pose()

    # Idle: slow breathing, 2.0 s loop
    breathe = dict(rest)
    breathe.update({'Chest': (1.6, 0.0, 0.9), 'Head': (-1.2, 2.2, 0.0),
                    'UpperArm.L': (2.5, 0.0, 0.0), 'UpperArm.R': (-2.5, 0.0, 0.0),
                    'Cape1': (2.0, 0.0, 0.8), 'Cape2': (1.5, 0.0, -1.0),
                    'Cape3': (1.5, 0.0, -1.4),
                    'Hips#pos': (0.0, 0.008, 0.0)})
    model.clip('Idle', 2.0, [(0.0, rest), (1.0, breathe), (2.0, rest)])

    # Walk: 1.0 s loop, contact / passing keys
    model.clip('Walk', 1.0, [
        (0.0, _walk_pose(1.0)),
        (0.25, _pass_pose(0.012, 3.0, 32.0)),
        (0.5, _walk_pose(-1.0)),
        (0.75, _pass_pose(0.012, 3.0, 32.0)),
        (1.0, _walk_pose(1.0)),
    ])

    # Run: 0.6 s loop, deeper lean and bent arms
    model.clip('Run', 0.6, [
        (0.0, _run_pose(1.0)),
        (0.15, _pass_pose(0.03, 9.0, 40.0)),
        (0.30, _run_pose(-1.0)),
        (0.45, _pass_pose(0.03, 9.0, 40.0)),
        (0.60, _run_pose(1.0)),
    ])

    # Attack: 0.40 s, matches the 0.07 + 0.09 + 0.29 melee timings
    windup = dict(rest)
    windup.update({'Chest': (-8.0, -18.0, 0.0), 'Head': (0.0, -12.0, 0.0),
                   'UpperArm.L': (-12.0, 0.0, 0.0),
                   'UpperArm.R': (-150.0, 0.0, 22.0), 'Forearm.R': (-42.0, 0.0, 0.0),
                   'Cape1': (-6.0, 0.0, 0.0), 'Cape2': (-5.0, 0.0, 0.0),
                   'Hips#pos': (0.0, 0.004, 0.0)})
    strike = dict(rest)
    strike.update({'Chest': (10.0, 24.0, 0.0), 'Head': (0.0, 12.0, 0.0),
                   'UpperArm.L': (22.0, 0.0, 0.0),
                   'UpperArm.R': (-62.0, 0.0, -26.0), 'Forearm.R': (-8.0, 0.0, 0.0),
                   'Thigh.L': (-16.0, 0.0, 0.0), 'Shin.L': (14.0, 0.0, 0.0),
                   'Cape1': (16.0, 0.0, 6.0), 'Cape2': (12.0, 0.0, 8.0),
                   'Cape3': (10.0, 0.0, 8.0),
                   'Hips#pos': (0.0, -0.012, 0.0)})
    follow = dict(rest)
    follow.update({'Chest': (4.0, 12.0, 0.0), 'Head': (0.0, 6.0, 0.0),
                   'UpperArm.L': (8.0, 0.0, 0.0),
                   'UpperArm.R': (-25.0, 0.0, -45.0), 'Forearm.R': (5.0, 0.0, 0.0),
                   'Cape1': (10.0, 0.0, 4.0), 'Cape2': (8.0, 0.0, 6.0)})
    model.clip('Attack', 0.40, [(0.0, rest), (0.10, windup), (0.17, strike),
                                (0.28, follow), (0.40, rest)])

    # Cast: 0.40 s, the left hand throws the soul bolt
    gather = dict(rest)
    gather.update({'Chest': (-2.0, -10.0, 0.0), 'Head': (0.0, -5.0, 0.0),
                   'UpperArm.L': (-38.0, 0.0, 0.0), 'Forearm.L': (-52.0, 0.0, 0.0),
                   'Cape1': (-4.0, 0.0, 0.0)})
    release = dict(rest)
    release.update({'Chest': (6.0, 10.0, 0.0), 'Head': (0.0, 6.0, 0.0),
                    'UpperArm.L': (-88.0, 0.0, 0.0), 'Forearm.L': (-6.0, 0.0, 0.0),
                    'Cape1': (10.0, 0.0, 0.0), 'Cape2': (8.0, 0.0, 0.0),
                    'Hips#pos': (0.0, -0.006, 0.0)})
    model.clip('Cast', 0.40, [(0.0, rest), (0.13, gather), (0.23, release),
                              (0.40, rest)])

    # Hit: 0.30 s recoil
    flinch = dict(rest)
    flinch.update({'Chest': (-13.0, 0.0, 0.0), 'Head': (-16.0, 0.0, 0.0),
                   'UpperArm.L': (22.0, 0.0, 10.0), 'UpperArm.R': (16.0, 0.0, -10.0),
                   'Shin.L': (12.0, 0.0, 0.0), 'Shin.R': (12.0, 0.0, 0.0),
                   'Cape1': (-14.0, 0.0, 0.0), 'Cape2': (-10.0, 0.0, 0.0),
                   'Hips#pos': (0.0, -0.03, 0.0)})
    settle = dict(rest)
    settle.update({'Chest': (-5.0, 0.0, 0.0), 'Head': (-6.0, 0.0, 0.0),
                   'UpperArm.L': (8.0, 0.0, 4.0), 'UpperArm.R': (6.0, 0.0, -4.0),
                   'Shin.L': (5.0, 0.0, 0.0), 'Shin.R': (5.0, 0.0, 0.0),
                   'Cape1': (-4.0, 0.0, 0.0),
                   'Hips#pos': (0.0, -0.012, 0.0)})
    model.clip('Hit', 0.30, [(0.0, rest), (0.07, flinch), (0.17, settle),
                             (0.30, rest)])

    # Dash: 0.22 s forward lunge
    lunge = dict(rest)
    lunge.update({'Chest': (26.0, 0.0, 0.0), 'Head': (-14.0, 0.0, 0.0),
                  'Thigh.L': (-52.0, 0.0, 0.0), 'Shin.L': (38.0, 0.0, 0.0),
                  'Thigh.R': (36.0, 0.0, 0.0), 'Shin.R': (26.0, 0.0, 0.0),
                  'UpperArm.L': (34.0, 0.0, 0.0), 'UpperArm.R': (30.0, 0.0, 0.0),
                  'Forearm.L': (-30.0, 0.0, 0.0), 'Forearm.R': (-30.0, 0.0, 0.0),
                  'Cape1': (38.0, 0.0, 0.0), 'Cape2': (18.0, 0.0, 0.0),
                  'Cape3': (14.0, 0.0, 0.0),
                  'Hips#pos': (0.0, -0.06, 0.0)})
    recover = dict(rest)
    recover.update({'Chest': (10.0, 0.0, 0.0), 'Thigh.L': (-18.0, 0.0, 0.0),
                    'Shin.L': (16.0, 0.0, 0.0), 'Thigh.R': (12.0, 0.0, 0.0),
                    'Cape1': (14.0, 0.0, 0.0), 'Cape2': (8.0, 0.0, 0.0),
                    'Hips#pos': (0.0, -0.02, 0.0)})
    model.clip('Dash', 0.22, [(0.0, rest), (0.06, lunge), (0.16, lunge),
                              (0.22, recover)])

    # Block: ~0.7 s loop, shield raised in front of the chest
    guard = dict(rest)
    guard.update({'Chest': (7.0, 12.0, 0.0), 'Head': (-4.0, 8.0, 0.0),
                  'UpperArm.L': (-58.0, 0.0, 26.0), 'Forearm.L': (-72.0, 0.0, 0.0),
                  'UpperArm.R': (16.0, 0.0, 14.0), 'Forearm.R': (-40.0, 0.0, 0.0),
                  'Thigh.L': (-14.0, 0.0, 0.0), 'Shin.L': (22.0, 0.0, 0.0),
                  'Thigh.R': (10.0, 0.0, 0.0), 'Shin.R': (18.0, 0.0, 0.0),
                  'Cape1': (6.0, 0.0, 0.0), 'Cape2': (4.0, 0.0, 0.0),
                  'Hips#pos': (0.0, -0.045, 0.0)})
    guard_breath = dict(guard)
    guard_breath.update({'Chest': (8.5, 12.0, 0.0),
                         'Cape1': (8.0, 0.0, 0.0),
                         'Hips#pos': (0.0, -0.052, 0.0)})
    model.clip('Block', 0.70, [(0.0, guard), (0.35, guard_breath), (0.70, guard)])

    # Death: ~0.9 s collapse, the runtime holds the last frame
    buckle = dict(rest)
    buckle.update({'Chest': (-12.0, 0.0, 0.0), 'Head': (-20.0, 0.0, 0.0),
                   'Thigh.L': (-34.0, 0.0, 0.0), 'Shin.L': (72.0, 0.0, 0.0),
                   'Thigh.R': (-30.0, 0.0, 0.0), 'Shin.R': (68.0, 0.0, 0.0),
                   'UpperArm.L': (-20.0, 0.0, 24.0), 'UpperArm.R': (-14.0, 0.0, -24.0),
                   'Cape1': (-10.0, 0.0, 0.0), 'Cape2': (-8.0, 0.0, 0.0),
                   'Hips#pos': (0.0, -0.30, 0.0)})
    fall = dict(rest)
    fall.update({'Chest': (38.0, 0.0, 0.0), 'Head': (16.0, 0.0, 0.0),
                 'Thigh.L': (-58.0, 0.0, 0.0), 'Shin.L': (96.0, 0.0, 0.0),
                 'Thigh.R': (-52.0, 0.0, 0.0), 'Shin.R': (92.0, 0.0, 0.0),
                 'UpperArm.L': (-64.0, 0.0, 34.0), 'UpperArm.R': (-58.0, 0.0, -34.0),
                 'Forearm.L': (-30.0, 0.0, 0.0), 'Forearm.R': (-30.0, 0.0, 0.0),
                 'Cape1': (-30.0, 0.0, 0.0), 'Cape2': (-8.0, 0.0, 0.0),
                 'Cape3': (-4.0, 0.0, 0.0),
                 'Hips#pos': (0.0, -0.52, 0.0)})
    dead = dict(rest)
    dead.update({'Chest': (74.0, 0.0, 0.0), 'Head': (22.0, 0.0, 0.0),
                 'Thigh.L': (-72.0, 0.0, 0.0), 'Shin.L': (104.0, 0.0, 0.0),
                 'Thigh.R': (-66.0, 0.0, 0.0), 'Shin.R': (98.0, 0.0, 0.0),
                 'UpperArm.L': (-96.0, 0.0, 42.0), 'UpperArm.R': (-90.0, 0.0, -42.0),
                 'Forearm.L': (-36.0, 0.0, 0.0), 'Forearm.R': (-36.0, 0.0, 0.0),
                 'Cape1': (-68.0, 0.0, 0.0), 'Cape2': (-8.0, 0.0, 0.0),
                 'Cape3': (-4.0, 0.0, 0.0),
                 'Hips#pos': (0.0, -0.74, 0.0)})
    model.clip('Death', 0.90, [(0.0, rest), (0.25, buckle), (0.55, fall),
                               (0.90, dead)])


def build_knight():
    """Knight v2: chamfered armour, cape chain, 25 bones, 9 clips.

    Authored at 1.8 m facing +Z; the rig uses axis aligned bones so every clip
    is a plain Euler rotation about the joint (see tools/gothic_core.py).
    """
    model = Model('knight', 'player', skinned=True)
    model.material('steel', STEEL, 0.45, surface=14, tex='metal_detail')
    model.material('steelDark', STEEL_DARK, 0.55, surface=14, tex='metal_detail')
    model.material('gold', GOLD, 0.38, surface=14, tex='metal_detail')
    model.material('blade', BLADE, 0.30, surface=14, tex='metal_detail')
    model.material('cloth', CLOTH_RED, 0.88, surface=16, tex='cloth_detail')
    model.material('leather', LEATHER, 0.90, surface=16, tex='cloth_detail')
    model.material('void', VOID, 1.00, surface=0)

    for name, parent, head in KNIGHT_BONES:
        model.bone(name, parent, head)
    _knight_geometry(model)
    _knight_clips(model)
    return model


# --------------------------------------------------------------------------
# S3 - grave warden (skinned, 24 bones, 7 phase clips)
# --------------------------------------------------------------------------

WARDEN_BONES = (
    ('Root', None, (0.0, 0.0, 0.0)),
    ('Hips', 'Root', (0.0, 1.95, 0.0)),
    ('Spine', 'Hips', (0.0, 2.22, 0.0)),
    ('Chest', 'Spine', (0.0, 2.58, 0.0)),
    ('Neck', 'Chest', (0.0, 3.06, 0.0)),
    ('Head', 'Neck', (0.0, 3.20, 0.0)),
    ('Shoulder.L', 'Chest', (-0.32, 2.96, 0.0)),
    ('UpperArm.L', 'Shoulder.L', (-0.74, 2.90, 0.0)),
    ('Forearm.L', 'UpperArm.L', (-0.80, 2.30, 0.0)),
    ('Hand.L', 'Forearm.L', (-0.82, 1.76, 0.0)),
    ('Shoulder.R', 'Chest', (0.32, 2.96, 0.0)),
    ('UpperArm.R', 'Shoulder.R', (0.74, 2.90, 0.0)),
    ('Forearm.R', 'UpperArm.R', (0.80, 2.30, 0.0)),
    ('Hand.R', 'Forearm.R', (0.82, 1.76, 0.0)),
    ('Thigh.L', 'Hips', (-0.33, 1.88, 0.0)),
    ('Shin.L', 'Thigh.L', (-0.35, 1.05, 0.0)),
    ('Foot.L', 'Shin.L', (-0.35, 0.22, 0.0)),
    ('Thigh.R', 'Hips', (0.33, 1.88, 0.0)),
    ('Shin.R', 'Thigh.R', (0.35, 1.05, 0.0)),
    ('Foot.R', 'Shin.R', (0.35, 0.22, 0.0)),
    ('Halberd', 'Hand.R', (0.95, 1.80, 0.20)),
    ('Cape1', 'Chest', (0.0, 2.92, -0.46)),
    ('Cape2', 'Cape1', (0.0, 2.20, -0.56)),
    ('Cape3', 'Cape2', (0.0, 1.45, -0.62)),
)


def _warden_geometry(model):
    # ---- legs -----------------------------------------------------------
    for s, side in ((-1.0, 'L'), (1.0, 'R')):
        x = s * 0.34
        v, t = lathe([(0.235, 1.05), (0.275, 1.50), (0.295, 1.92)], 8)
        model.add('armor', xform(place((x, 0.0, 0.0)), v), t,
                  bone='Thigh.' + side, crease=50.0)
        v, t = sphere(0.255, 8, 5)
        model.add('armorDark',
                  xform(place((x, 1.05, 0.03), scale=(1.0, 0.90, 1.08)), v), t,
                  weights={'Thigh.' + side: 0.5, 'Shin.' + side: 0.5}, crease=60.0)
        v, t = cone(0.095, 0.28, 5)
        model.add('armorDark', xform(place((x, 1.07, 0.27), rot=(70.0, 0.0, 0.0)), v),
                  t, weights={'Thigh.' + side: 0.5, 'Shin.' + side: 0.5},
                  crease=30.0)
        v, t = lathe([(0.185, 0.22), (0.245, 0.62), (0.255, 1.05)], 10)
        model.add('armor', xform(place((x, 0.0, 0.0)), v), t,
                  bone='Shin.' + side, crease=50.0)
        v, t = cone(0.085, 0.24, 5)
        model.add('armorDark', xform(place((x, 0.66, 0.24), rot=(58.0, 0.0, 0.0)), v),
                  t, bone='Shin.' + side, crease=30.0)
        v, t = box(0.34, 0.22, 0.66, 0.05)
        model.add('armorDark', xform(place((x, 0.11, 0.10)), v), t,
                  bone='Foot.' + side, crease=30.0)
        v, t = box(0.30, 0.17, 0.24, 0.04)
        model.add('armor', xform(place((x, 0.085, 0.47)), v), t,
                  bone='Foot.' + side, crease=30.0)
        # tasset plate over the thigh
        v, t = box(0.34, 0.56, 0.10, 0.03)
        model.add('armor', xform(place((s * 0.36, 1.62, 0.30),
                                       rot=(-8.0, s * 16.0, 0.0)), v), t,
                  weights={'Hips': 0.5, 'Thigh.' + side: 0.5}, crease=30.0)

    # ---- hips, belt, tabard --------------------------------------------
    v, t = box(0.92, 0.44, 0.62, 0.08)
    model.add('armorDark', xform(place((0.0, 1.92, 0.0)), v), t, bone='Hips',
              crease=35.0)
    v, t = box(1.00, 0.17, 0.70, 0.03)
    model.add('armor', xform(place((0.0, 2.13, 0.0)), v), t, bone='Hips',
              crease=30.0)
    v, t = sphere(0.14, 8, 5)
    model.add('armor', xform(place((0.0, 2.13, 0.36), scale=(1.0, 1.1, 0.7)), v), t,
              bone='Hips', crease=50.0)
    v, t = box(0.10, 0.10, 0.05)
    model.add('rune', xform(place((0.0, 2.13, 0.46), rot=(0.0, 0.0, 45.0)), v), t,
              bone='Hips', crease=30.0)
    v, t = box(0.62, 1.16, 0.05)
    model.add('cloth', xform(place((0.0, 1.45, 0.44), rot=(-4.0, 0.0, 0.0)), v), t,
              bone='Hips', crease=30.0)
    for s, side in ((-1.0, 'L'), (1.0, 'R')):
        v, t = box(0.22, 0.86, 0.05)
        model.add('cloth', xform(place((s * 0.52, 1.56, 0.06),
                                       rot=(-4.0, s * 12.0, 0.0)), v), t,
                  weights={'Hips': 0.6, 'Thigh.' + side: 0.4}, crease=30.0)

    # ---- torso ----------------------------------------------------------
    v, t = lathe([(0.42, 2.10), (0.46, 2.30), (0.50, 2.50)], 12)
    model.add('armorDark', xform(place(scale=(1.0, 1.0, 0.74)), v), t, bone='Spine',
              crease=50.0)
    v, t = lathe([(0.50, 2.45), (0.60, 2.70), (0.62, 2.90), (0.46, 3.08)], 14)
    model.add('armor', xform(place(scale=(1.0, 1.0, 0.72)), v), t, bone='Chest',
              crease=50.0)
    v, t = box(0.20, 0.62, 0.08, 0.02)
    model.add('armorDark', xform(place((0.0, 2.74, 0.42)), v), t, bone='Chest',
              crease=30.0)
    v, t = box(0.36, 0.36, 0.05)
    model.add('rune', xform(place((0.0, 2.80, 0.47), rot=(0.0, 0.0, 45.0)), v), t,
              bone='Chest', crease=30.0)
    v, t = box(0.72, 0.10, 0.06, 0.02)
    model.add('armorDark', xform(place((0.0, 2.52, 0.40)), v), t, bone='Chest',
              crease=30.0)
    v, t = lathe([(0.30, 3.02), (0.24, 3.14), (0.22, 3.22)], 10)
    model.add('armorDark', xform(place(scale=(1.0, 1.0, 0.92)), v), t,
              weights={'Chest': 0.5, 'Neck': 0.5}, crease=50.0)

    # ---- pauldrons and arms --------------------------------------------
    for s, side in ((-1.0, 'L'), (1.0, 'R')):
        v, t = sphere(0.40, 12, 7)
        model.add('armor', xform(place((s * 0.76, 2.95, 0.0),
                                       scale=(1.0, 0.72, 1.05)), v), t,
                  bone='Shoulder.' + side, crease=60.0)
        v, t = sphere(0.34, 10, 6)
        model.add('armorDark', xform(place((s * 0.82, 2.74, 0.0),
                                           scale=(1.0, 0.62, 1.02)), v), t,
                  bone='Shoulder.' + side, crease=60.0)
        v, t = cone(0.12, 0.44, 5)
        model.add('armorDark', xform(place((s * 0.96, 3.20, 0.0),
                                           rot=(0.0, 0.0, -s * 30.0)), v), t,
                  bone='Shoulder.' + side, crease=30.0)
        v, t = cone(0.10, 0.36, 5)
        model.add('armorDark', xform(place((s * 0.70, 3.30, 0.0),
                                           rot=(0.0, 0.0, -s * 10.0)), v), t,
                  bone='Shoulder.' + side, crease=30.0)
        v, t = torus(0.34, 0.05, 14, 5)
        model.add('rune', xform(place((s * 0.78, 2.84, 0.0)), v), t,
                  bone='Shoulder.' + side, crease=50.0)
        v, t = tube([(s * 0.74, 2.90, 0.0), (s * 0.78, 2.60, 0.0),
                     (s * 0.80, 2.30, 0.0)], [0.20, 0.19, 0.18], 8)
        model.add('armorDark', v, t, bone='UpperArm.' + side, crease=50.0)
        v, t = sphere(0.20, 8, 5)
        model.add('armor', xform(place((s * 0.80, 2.30, 0.0)), v), t,
                  weights={'UpperArm.' + side: 0.5, 'Forearm.' + side: 0.5},
                  crease=60.0)
        v, t = tube([(s * 0.80, 2.30, 0.0), (s * 0.81, 2.02, 0.0),
                     (s * 0.82, 1.76, 0.0)], [0.18, 0.20, 0.17], 8)
        model.add('armor', v, t, bone='Forearm.' + side, crease=50.0)
        v, t = box(0.28, 0.32, 0.30, 0.04)
        model.add('armorDark', xform(place((s * 0.83, 1.62, 0.03)), v), t,
                  bone='Hand.' + side, crease=30.0)

    # ---- horned great helm ---------------------------------------------
    v, t = lathe([(0.30, 3.16), (0.34, 3.32), (0.34, 3.52), (0.26, 3.66),
                  (0.0, 3.70)], 12)
    model.add('armor', xform(place(scale=(1.0, 1.0, 1.08)), v), t, bone='Head',
              crease=55.0)
    v, t = box(0.52, 0.11, 0.12, 0.03)
    model.add('armorDark', xform(place((0.0, 3.37, 0.30)), v), t, bone='Head',
              crease=30.0)
    for s in (-1.0, 1.0):
        v, t = box(0.13, 0.055, 0.05)
        model.add('eyes', xform(place((s * 0.115, 3.37, 0.365)), v), t, bone='Head',
                  crease=20.0)
        v, t = tube([(s * 0.28, 3.50, 0.0), (s * 0.52, 3.62, 0.04),
                     (s * 0.62, 3.74, 0.12)], [0.105, 0.085, 0.03], 6)
        model.add('armorDark', v, t, bone='Head', crease=50.0)

    # ---- back cape (closed slab on the cape chain) ----------------------
    rows, cols = 10, 7
    grid = np.zeros((rows, cols, 3))
    for r in range(rows):
        f = r / (rows - 1.0)
        y = 2.98 - f * 2.10
        half = 0.55 + 0.25 * f
        z = -0.46 - 0.20 * f - 0.06 * math.sin(f * PI)
        for c in range(cols):
            u = (c / (cols - 1.0)) * 2.0 - 1.0
            grid[r, c] = (u * half, y, z + 0.07 * (u * u) * (1.0 - f))
    v, t = slab(grid, (0.0, 0.0, -0.05))
    model.add('cloth', v, t,
              weights=blend_chain(1, [(2.96, 'Chest'), (2.80, 'Cape1'),
                                      (2.20, 'Cape2'), (1.45, 'Cape3')]),
              crease=40.0)

    # ---- halberd (right hand, upright in the bind pose) -----------------
    v, t = cylinder(0.055, 0.055, 3.30, 8)
    model.add('armorDark', xform(place((0.95, 1.80, 0.20)), v), t, bone='Halberd',
              crease=45.0)
    v, t = sphere(0.085, 6, 4)
    model.add('weapon', xform(place((0.95, 0.14, 0.20)), v), t, bone='Halberd',
              crease=50.0)
    axe = [(0.0, 0.36), (0.34, 0.42), (0.48, 0.10), (0.34, -0.24), (0.0, -0.32)]
    v, t = extrude(axe, 0.07)
    model.add('weapon', xform(place((0.95, 2.72, 0.24), rot=(0.0, -90.0, 0.0)), v), t,
              bone='Halberd', crease=25.0)
    v, t = box(0.24, 0.11, 0.06, 0.015)
    model.add('weapon', xform(place((0.83, 2.74, 0.20)), v), t, bone='Halberd',
              crease=30.0)
    v, t = cone(0.085, 0.56, 6)
    model.add('weapon', xform(place((0.95, 3.10, 0.20)), v), t, bone='Halberd',
              crease=30.0)
    v, t = box(0.10, 0.18, 0.11)
    model.add('rune', xform(place((0.95, 2.30, 0.20)), v), t, bone='Halberd',
              crease=30.0)


def _warden_rest():
    return {
        'Chest': (0.0, 0.0, 0.0), 'Head': (0.0, 0.0, 0.0),
        'UpperArm.L': (0.0, 0.0, 0.0), 'UpperArm.R': (0.0, 0.0, 0.0),
        'Forearm.L': (0.0, 0.0, 0.0), 'Forearm.R': (0.0, 0.0, 0.0),
        'Thigh.L': (0.0, 0.0, 0.0), 'Thigh.R': (0.0, 0.0, 0.0),
        'Shin.L': (0.0, 0.0, 0.0), 'Shin.R': (0.0, 0.0, 0.0),
        'Cape1': (0.0, 0.0, 0.0), 'Cape2': (0.0, 0.0, 0.0), 'Cape3': (0.0, 0.0, 0.0),
        'Hips#pos': (0.0, 0.0, 0.0),
    }


def _warden_stride(sign, lean, swing, knee, halberd_tilt=0.0):
    """sign = +1: the left leg is forward."""
    return {
        'Thigh.L': (-swing * sign, 0.0, 0.0),
        'Thigh.R': (swing * sign, 0.0, 0.0),
        'Shin.L': (14.0 if sign > 0 else knee, 0.0, 0.0),
        'Shin.R': (knee if sign > 0 else 14.0, 0.0, 0.0),
        'Foot.L': (-8.0 if sign > 0 else -16.0, 0.0, 0.0),
        'Foot.R': (-16.0 if sign > 0 else -8.0, 0.0, 0.0),
        'UpperArm.L': (18.0 * sign, 0.0, 0.0),
        'Forearm.L': (-16.0, 0.0, 0.0),
        'UpperArm.R': (-18.0 + halberd_tilt, 0.0, 0.0),
        'Forearm.R': (-24.0, 0.0, 0.0),
        'Chest': (lean, 5.0 * sign, 0.0),
        'Head': (-lean * 0.4, -4.0 * sign, 0.0),
        'Cape1': (10.0 + lean * 0.4, 0.0, 3.0 * sign),
        'Cape2': (8.0, 0.0, -4.0 * sign),
        'Cape3': (6.0, 0.0, -5.0 * sign),
        'Hips#pos': (0.0, -0.04, 0.0),
    }


def _warden_pass(lean, knee):
    return {
        'Thigh.L': (0.0, 0.0, 0.0),
        'Thigh.R': (0.0, 0.0, 0.0),
        'Shin.L': (8.0, 0.0, 0.0),
        'Shin.R': (knee, 0.0, 0.0),
        'UpperArm.L': (0.0, 0.0, 0.0),
        'Forearm.L': (-16.0, 0.0, 0.0),
        'UpperArm.R': (-18.0, 0.0, 0.0),
        'Forearm.R': (-24.0, 0.0, 0.0),
        'Chest': (lean, 0.0, 0.0),
        'Head': (-lean * 0.4, 0.0, 0.0),
        'Cape1': (8.0 + lean * 0.4, 0.0, 0.0),
        'Cape2': (6.0, 0.0, 0.0),
        'Cape3': (5.0, 0.0, 0.0),
        'Hips#pos': (0.0, 0.02, 0.0),
    }


def _warden_clips(model):
    rest = _warden_rest()

    # Spawn: 0.8 s, rises out of the grave (the game also lifts the root)
    kneel = dict(rest)
    kneel.update({'Chest': (46.0, 0.0, 0.0), 'Head': (22.0, 0.0, 0.0),
                  'Thigh.L': (-72.0, 0.0, 0.0), 'Shin.L': (118.0, 0.0, 0.0),
                  'Thigh.R': (-68.0, 0.0, 0.0), 'Shin.R': (112.0, 0.0, 0.0),
                  'UpperArm.L': (-34.0, 0.0, 0.0), 'Forearm.L': (-40.0, 0.0, 0.0),
                  'UpperArm.R': (-30.0, 0.0, 0.0), 'Forearm.R': (-46.0, 0.0, 0.0),
                  'Cape1': (-30.0, 0.0, 0.0), 'Cape2': (-10.0, 0.0, 0.0),
                  'Hips#pos': (0.0, -0.98, 0.0)})
    rise = dict(rest)
    rise.update({'Chest': (18.0, 0.0, 0.0), 'Head': (-6.0, 0.0, 0.0),
                 'Thigh.L': (-30.0, 0.0, 0.0), 'Shin.L': (52.0, 0.0, 0.0),
                 'Thigh.R': (-26.0, 0.0, 0.0), 'Shin.R': (48.0, 0.0, 0.0),
                 'UpperArm.L': (-10.0, 0.0, 0.0), 'UpperArm.R': (-12.0, 0.0, 0.0),
                 'Cape1': (-8.0, 0.0, 0.0),
                 'Hips#pos': (0.0, -0.34, 0.0)})
    model.clip('Spawn', 0.80, [(0.0, kneel), (0.45, rise), (0.80, rest)])

    # Stalk: ~1.0 s loop, heavy menacing stride
    model.clip('Stalk', 1.0, [
        (0.0, _warden_stride(1.0, 10.0, 26.0, 34.0)),
        (0.25, _warden_pass(10.0, 30.0)),
        (0.5, _warden_stride(-1.0, 10.0, 26.0, 34.0)),
        (0.75, _warden_pass(10.0, 30.0)),
        (1.0, _warden_stride(1.0, 10.0, 26.0, 34.0)),
    ])

    # Windup: 0.7 s, rears back with the halberd raised
    windup = dict(rest)
    windup.update({'Chest': (-20.0, -14.0, 0.0), 'Head': (10.0, 8.0, 0.0),
                   'UpperArm.R': (-96.0, 0.0, 18.0), 'Forearm.R': (-36.0, 0.0, 0.0),
                   'UpperArm.L': (26.0, 0.0, 14.0), 'Forearm.L': (-30.0, 0.0, 0.0),
                   'Thigh.L': (-22.0, 0.0, 0.0), 'Shin.L': (30.0, 0.0, 0.0),
                   'Thigh.R': (18.0, 0.0, 0.0), 'Shin.R': (26.0, 0.0, 0.0),
                   'Cape1': (-12.0, 0.0, 0.0), 'Cape2': (-8.0, 0.0, 0.0),
                   'Hips#pos': (0.0, -0.16, 0.0)})
    windup_hold = dict(windup)
    windup_hold.update({'Chest': (-23.0, -16.0, 0.0),
                        'Hips#pos': (0.0, -0.19, 0.0)})
    model.clip('Windup', 0.70, [(0.0, rest), (0.45, windup), (0.70, windup_hold)])

    # Charge: 0.9 s, leaning forward with the halberd levelled
    charge_a = _warden_stride(1.0, 34.0, 46.0, 60.0, halberd_tilt=-62.0)
    charge_a.update({'Forearm.R': (-18.0, 0.0, 0.0), 'UpperArm.L': (34.0, 0.0, 0.0),
                     'Head': (-16.0, 0.0, 0.0),
                     'Cape1': (34.0, 0.0, 4.0), 'Cape2': (18.0, 0.0, -5.0),
                     'Cape3': (14.0, 0.0, -6.0),
                     'Hips#pos': (0.0, -0.10, 0.0)})
    charge_b = _warden_stride(-1.0, 34.0, 46.0, 60.0, halberd_tilt=-62.0)
    charge_b.update({'Forearm.R': (-18.0, 0.0, 0.0), 'UpperArm.L': (-34.0, 0.0, 0.0),
                     'Head': (-16.0, 0.0, 0.0),
                     'Cape1': (34.0, 0.0, -4.0), 'Cape2': (18.0, 0.0, 5.0),
                     'Cape3': (14.0, 0.0, 6.0),
                     'Hips#pos': (0.0, -0.10, 0.0)})
    model.clip('Charge', 0.90, [(0.0, charge_a), (0.30, charge_b),
                                (0.60, charge_a), (0.90, charge_b)])

    # Recover: 1.2 s (1.7 s on a wall hit), stumbles and straightens up
    stumble = dict(rest)
    stumble.update({'Chest': (26.0, 12.0, 0.0), 'Head': (-10.0, 0.0, 0.0),
                    'Thigh.L': (-34.0, 0.0, 0.0), 'Shin.L': (44.0, 0.0, 0.0),
                    'Thigh.R': (22.0, 0.0, 0.0), 'Shin.R': (30.0, 0.0, 0.0),
                    'UpperArm.L': (-20.0, 0.0, 10.0), 'UpperArm.R': (-48.0, 0.0, 0.0),
                    'Forearm.R': (-20.0, 0.0, 0.0),
                    'Cape1': (24.0, 0.0, 0.0), 'Cape2': (14.0, 0.0, 0.0),
                    'Hips#pos': (0.0, -0.14, 0.0)})
    settle = dict(rest)
    settle.update({'Chest': (10.0, 0.0, 0.0), 'Thigh.L': (-10.0, 0.0, 0.0),
                   'Shin.L': (14.0, 0.0, 0.0), 'UpperArm.R': (-24.0, 0.0, 0.0),
                   'Cape1': (8.0, 0.0, 0.0),
                   'Hips#pos': (0.0, -0.04, 0.0)})
    model.clip('Recover', 1.20, [(0.0, stumble), (0.55, settle), (1.20, rest)])

    # Hit: ~0.25 s recoil
    flinch = dict(rest)
    flinch.update({'Chest': (-14.0, 6.0, 0.0), 'Head': (-18.0, 0.0, 0.0),
                   'UpperArm.L': (24.0, 0.0, 12.0), 'UpperArm.R': (18.0, 0.0, -10.0),
                   'Shin.L': (14.0, 0.0, 0.0), 'Shin.R': (14.0, 0.0, 0.0),
                   'Cape1': (-16.0, 0.0, 0.0), 'Cape2': (-12.0, 0.0, 0.0),
                   'Hips#pos': (0.0, -0.06, 0.0)})
    model.clip('Hit', 0.25, [(0.0, rest), (0.07, flinch), (0.25, rest)])

    # Death: 1.0 s collapse (the game also sinks the root)
    buckle = dict(rest)
    buckle.update({'Chest': (-14.0, 0.0, 0.0), 'Head': (-22.0, 0.0, 0.0),
                   'Thigh.L': (-36.0, 0.0, 0.0), 'Shin.L': (74.0, 0.0, 0.0),
                   'Thigh.R': (-32.0, 0.0, 0.0), 'Shin.R': (70.0, 0.0, 0.0),
                   'UpperArm.L': (-22.0, 0.0, 26.0), 'UpperArm.R': (-16.0, 0.0, -26.0),
                   'Cape1': (-12.0, 0.0, 0.0), 'Cape2': (-8.0, 0.0, 0.0),
                   'Hips#pos': (0.0, -0.62, 0.0)})
    fall = dict(rest)
    fall.update({'Chest': (40.0, 0.0, 0.0), 'Head': (16.0, 0.0, 0.0),
                 'Thigh.L': (-60.0, 0.0, 0.0), 'Shin.L': (98.0, 0.0, 0.0),
                 'Thigh.R': (-54.0, 0.0, 0.0), 'Shin.R': (94.0, 0.0, 0.0),
                 'UpperArm.L': (-66.0, 0.0, 36.0), 'UpperArm.R': (-60.0, 0.0, -36.0),
                 'Forearm.L': (-30.0, 0.0, 0.0), 'Forearm.R': (-30.0, 0.0, 0.0),
                 'Cape1': (-30.0, 0.0, 0.0), 'Cape2': (-8.0, 0.0, 0.0),
                 'Hips#pos': (0.0, -1.06, 0.0)})
    dead = dict(rest)
    dead.update({'Chest': (76.0, 0.0, 0.0), 'Head': (22.0, 0.0, 0.0),
                 'Thigh.L': (-74.0, 0.0, 0.0), 'Shin.L': (106.0, 0.0, 0.0),
                 'Thigh.R': (-68.0, 0.0, 0.0), 'Shin.R': (100.0, 0.0, 0.0),
                 'UpperArm.L': (-98.0, 0.0, 44.0), 'UpperArm.R': (-92.0, 0.0, -44.0),
                 'Forearm.L': (-36.0, 0.0, 0.0), 'Forearm.R': (-36.0, 0.0, 0.0),
                 'Cape1': (-70.0, 0.0, 0.0), 'Cape2': (-8.0, 0.0, 0.0),
                 'Cape3': (-4.0, 0.0, 0.0),
                 'Hips#pos': (0.0, -1.50, 0.0)})
    model.clip('Death', 1.0, [(0.0, rest), (0.30, buckle), (0.62, fall),
                              (1.0, dead)])


def build_warden():
    """Grave warden v2: skinned, 24 bones, 7 phase clips, glowing eyes.

    3.6 m authored scale matching the legacy static model; the eyes are an
    emissive colour group bound to the Head bone so they follow the animation
    instead of floating at a hard coded offset.
    """
    model = Model('warden', 'warden', skinned=True)
    model.material('armor', (0.21, 0.22, 0.25), 0.50, surface=14,
                   tex='metal_detail')
    model.material('armorDark', (0.095, 0.10, 0.115), 0.62, surface=14,
                   tex='metal_detail')
    model.material('cloth', (0.30, 0.065, 0.06), 0.90, surface=16,
                   tex='cloth_detail')
    model.material('rune', (0.95, 0.38, 0.12), 0.30, surface=0, emissive=1.8,
                   tex='rune_detail')
    model.material('weapon', (0.62, 0.65, 0.70), 0.35, surface=14,
                   tex='metal_detail')
    model.material('eyes', (0.95, 0.55, 0.20), 0.20, surface=0, emissive=2.5)

    for name, parent, head in WARDEN_BONES:
        model.bone(name, parent, head)
    _warden_geometry(model)
    _warden_clips(model)
    return model


def limb(model, mat, points, radii, bone=None, weights=None, seg=8, crease=50.0):
    """Lofted limb: saves the tube boilerplate for arms, legs and ribs."""
    v, t = tube(points, radii, seg)
    model.add(mat, v, t, bone=bone, weights=weights, crease=crease)


# --------------------------------------------------------------------------
# S4 - zombie v2 (static, hunched risen corpse, arms clawing forward)
# --------------------------------------------------------------------------

def build_zombie():
    """Risen: hunched corpse with exposed ribs, torn rags and clawed hands.

    The runtime places FX eyes at (+-0.052, 1.462, 0.372), so the face sits at
    z ~ 0.36 and the sockets are dark geometry (no emissive group).
    """
    model = Model('zombie', 'zombie')
    model.material('skin', (0.35, 0.42, 0.30), 0.90, surface=0, tex='bone_detail')
    model.material('rag', (0.15, 0.135, 0.115), 0.96, surface=16, tex='cloth_detail')
    model.material('dark', (0.05, 0.05, 0.055), 1.00, surface=0)
    model.material('bone', (0.55, 0.52, 0.42), 0.80, surface=15, tex='bone_detail')

    for s in (-1.0, 1.0):
        x = s * 0.11
        v, t = box(0.13, 0.085, 0.27, 0.02)
        model.add('rag', xform(place((x, 0.042, 0.06)), v), t, crease=30.0)
        limb(model, 'skin', [(x, 0.08, 0.0), (x, 0.30, 0.03), (x, 0.47, 0.02)],
             [0.050, 0.062, 0.058], seg=7)
        v, t = sphere(0.072, 7, 5)
        model.add('skin', xform(place((x, 0.47, 0.045)), v), t, crease=60.0)
        limb(model, 'skin', [(x, 0.47, 0.02), (x * 1.05, 0.66, 0.01),
                             (x * 1.10, 0.86, 0.0)], [0.068, 0.085, 0.095], seg=8)

        # shoulder, reaching arm and claw
        v, t = sphere(0.105, 8, 5)
        model.add('skin', xform(place((s * 0.215, 1.37, 0.12)), v), t, crease=60.0)
        limb(model, 'skin', [(s * 0.215, 1.37, 0.12), (s * 0.225, 1.31, 0.26),
                             (s * 0.225, 1.27, 0.38)], [0.070, 0.062, 0.055], seg=7)
        v, t = sphere(0.062, 7, 5)
        model.add('skin', xform(place((s * 0.225, 1.27, 0.38)), v), t, crease=60.0)
        limb(model, 'skin', [(s * 0.225, 1.27, 0.38), (s * 0.215, 1.22, 0.52),
                             (s * 0.205, 1.18, 0.64)], [0.052, 0.050, 0.042], seg=7)
        v, t = box(0.095, 0.072, 0.11, 0.015)
        model.add('skin', xform(place((s * 0.20, 1.165, 0.69)), v), t, crease=30.0)
        for k in range(3):
            v, t = cone(0.018, 0.11, 4)
            model.add('bone', xform(place((s * 0.20 + (k - 1) * 0.03, 1.152, 0.745),
                                          rot=(104.0, 0.0, 0.0)), v), t, crease=30.0)

        # eye socket (the FX eye sits just in front of it)
        v, t = box(0.046, 0.042, 0.03)
        model.add('dark', xform(place((s * 0.052, 1.462, 0.352)), v), t, crease=20.0)

        # exposed ribs
        for i in range(4):
            y = 1.07 + i * 0.072
            z = 0.165 + i * 0.012
            limb(model, 'bone', [(s * 0.155, y, 0.03), (s * 0.175, y - 0.012, 0.10),
                                 (s * 0.11, y - 0.024, z), (s * 0.02, y - 0.03, z + 0.012)],
                 [0.017, 0.017, 0.016, 0.014], seg=5, crease=45.0)

    # pelvis, hunched torso, neck, skull
    v, t = box(0.34, 0.20, 0.22, 0.04)
    model.add('rag', xform(place((0.0, 0.90, 0.0)), v), t, crease=35.0)
    limb(model, 'skin', [(0.0, 0.96, 0.0), (0.0, 1.12, 0.05), (0.0, 1.28, 0.11),
                         (0.0, 1.38, 0.14)],
         [(0.11, 0.16), (0.12, 0.175), (0.125, 0.19), (0.10, 0.14)], seg=10)
    limb(model, 'skin', [(0.0, 1.38, 0.14), (0.0, 1.44, 0.20)], [0.070, 0.064], seg=8)
    v, t = sphere(0.125, 10, 7)
    model.add('skin', xform(place((0.0, 1.46, 0.25), scale=(0.92, 1.05, 1.05)), v), t,
              crease=60.0)
    v, t = box(0.15, 0.085, 0.13, 0.02)
    model.add('skin', xform(place((0.0, 1.375, 0.275)), v), t, crease=30.0)
    v, t = box(0.12, 0.022, 0.022)
    model.add('bone', xform(place((0.0, 1.412, 0.345)), v), t, crease=20.0)
    v, t = box(0.032, 0.032, 0.02)
    model.add('dark', xform(place((0.0, 1.432, 0.368)), v), t, crease=20.0)

    # sternum and spine knobs
    v, t = box(0.045, 0.30, 0.03, 0.008)
    model.add('bone', xform(place((0.0, 1.18, 0.185), rot=(-10.0, 0.0, 0.0)), v), t,
              crease=30.0)
    for i in range(5):
        y = 1.00 + i * 0.09
        v, t = box(0.055, 0.05, 0.045, 0.01)
        model.add('bone', xform(place((0.0, y, -0.10 + i * 0.022)), v), t, crease=30.0)

    # torn rags: shirt front, back flap and a ring of strips
    v, t = box(0.30, 0.17, 0.03)
    model.add('rag', xform(place((0.0, 1.31, 0.175), rot=(-14.0, 0.0, 0.0)), v), t,
              crease=30.0)
    v, t = box(0.28, 0.32, 0.03)
    model.add('rag', xform(place((0.0, 1.20, -0.125), rot=(9.0, 0.0, 0.0)), v), t,
              crease=30.0)
    for i in range(7):
        a = 2.0 * PI * i / 7.0 + 0.3
        length = 0.24 + 0.05 * ((i * 5) % 5)
        v, t = box(0.11, length, 0.025)
        model.add('rag', xform(place((math.cos(a) * 0.155, 0.86 - length * 0.5,
                                      math.sin(a) * 0.115),
                                     rot=(0.0, -math.degrees(a) + 90.0,
                                          0.08 * ((i % 3) - 1))), v), t, crease=30.0)
    return model


# --------------------------------------------------------------------------
# S4 - lich v2 (static, hovering caster)
# --------------------------------------------------------------------------

def build_lich():
    """Lich: 2.66 m robed caster that hovers; the hem tapers to y = 0.

    The runtime places FX eyes at (+-0.085, 2.02, 0.22): the skull sits at
    z ~ 0.08 with dark sockets, so the model never doubles the glow.
    """
    model = Model('lich', 'lich')
    model.material('robe', (0.13, 0.10, 0.17), 0.92, surface=16, tex='cloth_detail')
    model.material('robeDark', (0.055, 0.045, 0.075), 0.95, surface=16,
                   tex='cloth_detail')
    model.material('bone', (0.55, 0.52, 0.42), 0.78, surface=15, tex='bone_detail')
    model.material('rune', (0.45, 0.95, 0.35), 0.30, surface=0, emissive=1.8,
                   tex='rune_detail')
    model.material('staff', (0.16, 0.12, 0.09), 0.85, surface=13, tex='wood_detail')

    # robe body: pointed hem, flared skirt, narrow chest
    v, t = lathe([(0.02, 0.0), (0.26, 0.22), (0.46, 0.72), (0.43, 1.22),
                  (0.31, 1.58), (0.24, 1.76)], 18, cap_bottom=True, cap_top=True)
    model.add('robe', xform(place(scale=(1.0, 1.0, 0.86)), v), t, crease=55.0)
    for i in range(10):
        a = 2.0 * PI * i / 10.0 + 0.2
        length = 0.24 + 0.05 * ((i * 3) % 4)
        v, t = box(0.16, length, 0.035)
        model.add('robeDark', xform(place((math.cos(a) * 0.44, 0.34 + length * 0.30,
                                           math.sin(a) * 0.38),
                                          rot=(0.0, -math.degrees(a) + 90.0, 0.0)),
                                   v), t, crease=30.0)

    # sash with a rune buckle, exposed ribs in the chest opening
    v, t = box(0.62, 0.09, 0.52, 0.02)
    model.add('robeDark', xform(place((0.0, 1.14, 0.02)), v), t, crease=30.0)
    v, t = box(0.11, 0.11, 0.05)
    model.add('rune', xform(place((0.0, 1.14, 0.29), rot=(0.0, 0.0, 45.0)), v), t,
              crease=30.0)
    for i in range(4):
        y = 1.30 + i * 0.075
        for s in (-1.0, 1.0):
            limb(model, 'bone', [(s * 0.20, y, 0.10), (s * 0.235, y - 0.01, 0.19),
                                 (s * 0.13, y - 0.02, 0.27), (s * 0.02, y - 0.025, 0.29)],
                 [0.018, 0.018, 0.017, 0.014], seg=5, crease=45.0)

    # mantle over the shoulders
    v, t = lathe([(0.30, 1.60), (0.43, 1.76), (0.37, 1.92), (0.22, 1.96)], 16,
                 cap_bottom=False, cap_top=False)
    model.add('robeDark', xform(place(scale=(1.0, 1.0, 0.84)), v), t, crease=50.0)

    # pointed hood, brim and skull
    v, t = lathe([(0.25, 1.84), (0.285, 2.04), (0.215, 2.30), (0.09, 2.54),
                  (0.0, 2.66)], 14, cap_bottom=True, cap_top=False)
    model.add('robeDark', xform(place((0.0, 0.0, -0.07), scale=(1.0, 1.0, 0.94)), v),
              t, crease=50.0)
    v, t = torus(0.26, 0.03, 16, 6)
    model.add('robeDark', xform(place((0.0, 1.90, 0.02), rot=(72.0, 0.0, 0.0)), v), t,
              crease=50.0)
    v, t = box(0.46, 0.06, 0.22)
    model.add('robeDark', xform(place((0.0, 2.24, 0.07), rot=(-17.0, 0.0, 0.0)), v), t,
              crease=30.0)
    v, t = sphere(0.155, 12, 8)
    model.add('bone', xform(place((0.0, 2.02, 0.08), scale=(0.92, 1.05, 1.0)), v), t,
              crease=60.0)
    v, t = box(0.16, 0.085, 0.11, 0.015)
    model.add('bone', xform(place((0.0, 1.905, 0.155)), v), t, crease=30.0)
    v, t = box(0.12, 0.02, 0.02)
    model.add('bone', xform(place((0.0, 1.945, 0.215)), v), t, crease=20.0)
    for s in (-1.0, 1.0):
        v, t = box(0.055, 0.05, 0.03)
        model.add('robeDark', xform(place((s * 0.085, 2.02, 0.215)), v), t,
                  crease=20.0)
    v, t = box(0.035, 0.045, 0.03)
    model.add('robeDark', xform(place((0.0, 1.965, 0.225)), v), t, crease=20.0)

    # sleeves: left hangs, right reaches for the staff
    limb(model, 'robe', [(-0.36, 1.72, 0.02), (-0.42, 1.44, 0.03), (-0.44, 1.14, 0.02)],
         [0.14, 0.16, 0.20], seg=10)
    v, t = box(0.10, 0.12, 0.11, 0.015)
    model.add('bone', xform(place((-0.45, 1.04, 0.02)), v), t, crease=30.0)
    limb(model, 'robe', [(0.36, 1.74, 0.04), (0.42, 1.66, 0.24), (0.44, 1.62, 0.44)],
         [0.14, 0.16, 0.19], seg=10)
    v, t = box(0.10, 0.12, 0.11, 0.015)
    model.add('bone', xform(place((0.45, 1.60, 0.55)), v), t, crease=30.0)
    for i in range(5):
        a = 2.0 * PI * i / 5.0
        v, t = box(0.10, 0.22, 0.03)
        model.add('robeDark', xform(place((-0.44 + math.cos(a) * 0.17, 1.02,
                                           0.02 + math.sin(a) * 0.17),
                                          rot=(0.0, -math.degrees(a) + 90.0, 0.0)),
                                   v), t, crease=30.0)

    # tattered back cloak
    rows, cols = 8, 7
    grid = np.zeros((rows, cols, 3))
    for r in range(rows):
        f = r / (rows - 1.0)
        y = 1.86 - f * 1.50
        half = 0.34 + 0.20 * f
        z = -0.30 - 0.26 * f
        for c in range(cols):
            u = (c / (cols - 1.0)) * 2.0 - 1.0
            grid[r, c] = (u * half, y, z + 0.06 * (u * u))
    v, t = slab(grid, (0.0, 0.0, -0.03))
    model.add('robeDark', v, t, crease=40.0)

    # staff with a rune ring, orb and orbiting shards
    v, t = cylinder(0.032, 0.032, 2.40, 10)
    model.add('staff', xform(place((0.47, 1.20, 0.55)), v), t, crease=45.0)
    v, t = cone(0.06, 0.22, 6)
    model.add('staff', xform(place((0.47, 2.40, 0.55)), v), t, crease=30.0)
    v, t = torus(0.17, 0.034, 18, 6)
    model.add('staff', xform(place((0.47, 2.56, 0.55), rot=(90.0, 0.0, 0.0)), v), t,
              crease=50.0)
    v, t = sphere(0.10, 12, 8)
    model.add('rune', xform(place((0.47, 2.56, 0.55)), v), t, crease=50.0)
    for i in range(4):
        a = 2.0 * PI * i / 4.0 + 0.4
        v, t = box(0.05, 0.09, 0.05)
        model.add('rune', xform(place((0.47 + math.cos(a) * 0.30, 2.56,
                                       0.55 + math.sin(a) * 0.30),
                                      rot=(0.0, -math.degrees(a), 0.0)), v), t,
                  crease=30.0)

    # hover sigil just above the ground plane
    v, t = torus(0.62, 0.03, 20, 6)
    model.add('rune', xform(place((0.0, 0.12, 0.0)), v), t, crease=50.0)
    for i in range(6):
        a = 2.0 * PI * i / 6.0
        v, t = box(0.07, 0.07, 0.07)
        model.add('rune', xform(place((math.cos(a) * 0.62, 0.12, math.sin(a) * 0.62),
                                      rot=(45.0, -math.degrees(a), 0.0)), v), t,
                  crease=30.0)
    return model


# --------------------------------------------------------------------------
# S4 - boss v2 (static, the Hollow King)
# --------------------------------------------------------------------------

def build_boss():
    """The Hollow King: 4.6 m skeletal lord, bone wings, crown, chest core.

    The runtime adds the two glowing eyes at (+-0.24, 3.82, 0.42) and swaps the
    core material per phase, so the model only provides dark sockets and one
    `core` colour group that satisfies the glow heuristic.
    """
    model = Model('boss', 'boss')
    model.material('bone', (0.52, 0.49, 0.40), 0.78, surface=15, tex='bone_detail')
    model.material('boneDark', (0.17, 0.16, 0.14), 0.88, surface=15,
                   tex='bone_detail')
    model.material('crown', (0.62, 0.47, 0.18), 0.40, surface=14, tex='metal_detail')
    model.material('core', (0.95, 0.16, 0.30), 0.25, surface=0, emissive=2.4,
                   tex='crystal_detail')
    model.material('cloth', (0.11, 0.05, 0.09), 0.94, surface=16, tex='cloth_detail')

    for s in (-1.0, 1.0):
        x = s * 0.42
        # legs: femur, knee, tibia, clawed foot
        v, t = box(0.50, 0.20, 0.90, 0.05)
        model.add('boneDark', xform(place((x, 0.10, 0.14)), v), t, crease=30.0)
        limb(model, 'bone', [(x, 0.20, 0.0), (x, 0.66, 0.02), (x, 1.12, 0.0)],
             [0.17, 0.19, 0.21], seg=10)
        v, t = sphere(0.24, 10, 6)
        model.add('bone', xform(place((x, 1.12, 0.04)), v), t, crease=60.0)
        v, t = cone(0.10, 0.30, 5)
        model.add('boneDark', xform(place((x, 1.14, 0.26), rot=(72.0, 0.0, 0.0)), v),
                  t, crease=30.0)
        limb(model, 'bone', [(x, 1.12, 0.0), (x, 1.58, 0.0), (x * 0.95, 2.02, 0.0)],
             [0.21, 0.18, 0.19], seg=10)
        for k in range(3):
            v, t = cone(0.07, 0.30, 5)
            model.add('boneDark', xform(place((x + (k - 1) * 0.15, 0.16, 0.62),
                                              rot=(84.0, 0.0, 0.0)), v), t,
                      crease=30.0)

        # shoulder, arm, clawed hand
        v, t = sphere(0.40, 16, 10)
        model.add('bone', xform(place((s * 0.92, 3.52, 0.0),
                                      scale=(1.15, 0.85, 1.10)), v), t, crease=60.0)
        v, t = cone(0.13, 0.58, 6)
        model.add('boneDark', xform(place((s * 1.10, 3.86, 0.0),
                                          rot=(0.0, 0.0, -s * 28.0)), v), t,
                  crease=30.0)
        v, t = cone(0.11, 0.46, 6)
        model.add('boneDark', xform(place((s * 0.66, 3.92, 0.0),
                                          rot=(0.0, 0.0, -s * 10.0)), v), t,
                  crease=30.0)
        limb(model, 'bone', [(s * 0.92, 3.46, 0.02), (s * 0.98, 2.98, 0.02),
                             (s * 1.02, 2.46, 0.04)], [0.18, 0.16, 0.17], seg=12)
        v, t = sphere(0.20, 10, 6)
        model.add('bone', xform(place((s * 1.02, 2.46, 0.04)), v), t, crease=60.0)
        limb(model, 'bone', [(s * 1.02, 2.46, 0.04), (s * 1.04, 1.96, 0.16),
                             (s * 1.06, 1.56, 0.30)], [0.16, 0.14, 0.13], seg=12)
        v, t = box(0.32, 0.30, 0.32, 0.05)
        model.add('boneDark', xform(place((s * 1.06, 1.42, 0.34)), v), t, crease=30.0)
        for k in range(3):
            limb(model, 'boneDark',
                 [(s * 1.06 + (k - 1) * 0.11, 1.30, 0.36),
                  (s * 1.06 + (k - 1) * 0.13, 1.12, 0.40),
                  (s * 1.06 + (k - 1) * 0.14, 0.96, 0.44)],
                 [0.045, 0.038, 0.012], seg=6, crease=45.0)

        # bone wings: five ribs fanning out behind the shoulder
        for i, (ang, length) in enumerate(((0.85, 1.70), (1.08, 1.58), (1.30, 1.42),
                                           (1.52, 1.22), (1.74, 0.98))):
            cx = s * 0.55 + s * math.sin(ang) * length * 0.5
            cy = 3.45 + math.cos(ang) * length * 0.5
            limb(model, 'boneDark',
                 [(s * 0.55, 3.45, -0.55),
                  (s * 0.55 + s * math.sin(ang) * length * 0.5, cy, -0.62),
                  (s * 0.55 + s * math.sin(ang) * length, 3.45 + math.cos(ang) * length,
                   -0.70)],
                 [0.085, 0.06, 0.025], seg=6, crease=45.0)
            v, t = sphere(0.09, 8, 5)
            model.add('bone', xform(place((s * 0.55 + s * math.sin(ang) * length * 0.55,
                                           cy, -0.60)), v), t, crease=60.0)

    # pelvis, spine and ribs
    v, t = box(0.62, 0.34, 0.50, 0.08)
    model.add('bone', xform(place((0.0, 2.10, 0.0)), v), t, crease=35.0)
    for s in (-1.0, 1.0):
        v, t = sphere(0.30, 12, 8)
        model.add('bone', xform(place((s * 0.40, 2.16, 0.0),
                                      scale=(1.0, 0.80, 0.95)), v), t, crease=60.0)
    for i in range(11):
        y = 2.42 + i * 0.10
        v, t = box(0.27, 0.09, 0.27, 0.02)
        model.add('boneDark', xform(place((0.0, y, -0.06)), v), t, crease=30.0)
        if i % 2 == 0:
            v, t = cone(0.07, 0.34, 5)
            model.add('boneDark', xform(place((0.0, y, -0.24), rot=(-110.0, 0.0, 0.0)),
                                        v), t, crease=30.0)
    for i, (y, r) in enumerate(((2.58, 0.56), (2.74, 0.62), (2.90, 0.67),
                                (3.06, 0.69), (3.22, 0.66), (3.38, 0.58))):
        v, t = torus(r, 0.055, 24, 7)
        model.add('bone', xform(place((0.0, y, 0.02)), v), t, crease=50.0)
    v, t = box(0.19, 0.98, 0.10, 0.02)
    model.add('bone', xform(place((0.0, 2.98, 0.62)), v), t, crease=30.0)

    # chest core (glow group, swapped per phase by the runtime)
    v, t = sphere(0.36, 18, 12)
    model.add('core', xform(place((0.0, 2.98, 0.02), scale=(1.0, 1.15, 1.0)), v), t,
              crease=60.0)
    for i in range(4):
        a = PI * 0.25 + i * PI * 0.5
        v, t = sphere(0.10, 10, 6)
        model.add('core', xform(place((math.cos(a) * 0.52, 2.98, math.sin(a) * 0.52)),
                                v), t, crease=60.0)

    # skull: face sits at z ~ 0.42 so the FX eyes land in the sockets
    v, t = sphere(0.40, 16, 11)
    model.add('bone', xform(place((0.0, 3.86, 0.04), scale=(0.95, 1.05, 1.05)), v), t,
              crease=60.0)
    v, t = box(0.46, 0.25, 0.42, 0.04)
    model.add('bone', xform(place((0.0, 3.62, 0.16)), v), t, crease=30.0)
    v, t = box(0.36, 0.05, 0.05)
    model.add('boneDark', xform(place((0.0, 3.54, 0.38)), v), t, crease=20.0)
    for k in range(6):
        v, t = box(0.045, 0.07, 0.04)
        model.add('bone', xform(place((-0.15 + k * 0.06, 3.52, 0.40)), v), t,
                  crease=20.0)
    for s in (-1.0, 1.0):
        v, t = box(0.15, 0.13, 0.07)
        model.add('boneDark', xform(place((s * 0.24, 3.82, 0.40)), v), t, crease=20.0)
        v, t = box(0.16, 0.07, 0.12)
        model.add('bone', xform(place((s * 0.33, 3.70, 0.30)), v), t, crease=30.0)
        v, t = box(0.12, 0.10, 0.10)
        model.add('bone', xform(place((s * 0.34, 3.96, 0.26)), v), t, crease=30.0)
    v, t = box(0.07, 0.11, 0.06)
    model.add('boneDark', xform(place((0.0, 3.70, 0.42)), v), t, crease=20.0)

    # crown: band, inner ring and spikes
    v, t = torus(0.34, 0.05, 24, 7)
    model.add('crown', xform(place((0.0, 4.22, 0.0)), v), t, crease=50.0)
    v, t = torus(0.24, 0.035, 20, 6)
    model.add('crown', xform(place((0.0, 4.36, 0.0)), v), t, crease=50.0)
    for i in range(8):
        a = 2.0 * PI * i / 8.0
        v, t = cone(0.07, 0.32, 6)
        model.add('crown', xform(place((math.cos(a) * 0.34, 4.26, math.sin(a) * 0.34)),
                                 v), t, crease=30.0)
    for i in range(4):
        a = 2.0 * PI * i / 4.0 + PI * 0.25
        v, t = cone(0.06, 0.42, 6)
        model.add('crown', xform(place((math.cos(a) * 0.24, 4.40, math.sin(a) * 0.24)),
                                 v), t, crease=30.0)

    # tattered cloak and tabard
    rows, cols = 12, 9
    grid = np.zeros((rows, cols, 3))
    for r in range(rows):
        f = r / (rows - 1.0)
        y = 3.60 - f * 3.10
        half = 0.85 + 0.25 * f
        z = -0.62 - 0.20 * f - 0.08 * math.sin(f * PI)
        for c in range(cols):
            u = (c / (cols - 1.0)) * 2.0 - 1.0
            grid[r, c] = (u * half, y, z + 0.10 * (u * u) * (1.0 - f))
    v, t = slab(grid, (0.0, 0.0, -0.06))
    model.add('cloth', v, t, crease=40.0)
    for x, h in ((-0.75, 0.70), (-0.25, 0.45), (0.30, 0.60), (0.80, 0.40)):
        v, t = box(0.40, h, 0.07)
        model.add('cloth', xform(place((x, 0.72 - h * 0.5, -0.86),
                                       rot=(6.0, 0.0, 0.0)), v), t, crease=30.0)
    v, t = box(0.80, 1.30, 0.06)
    model.add('cloth', xform(place((0.0, 1.55, 0.34), rot=(4.0, 0.0, 0.0)), v), t,
              crease=30.0)
    return model


# --------------------------------------------------------------------------
# S4 - props v2 (same footprint and height as the legacy props)
# --------------------------------------------------------------------------

def _stone_set(model, name, stone=(0.30, 0.305, 0.34), rough=0.90):
    model.material('stone', stone, rough, surface=12, tex='stone_detail')


def build_headstone_a():
    """Round topped headstone with a carved cross, 0.90 x 1.34 x 0.34 m."""
    model = Model('headstone_a', 'headstone_a')
    _stone_set(model, 'headstone_a', (0.30, 0.305, 0.34), 0.88)
    model.material('inset', (0.085, 0.088, 0.10), 0.95, surface=0)

    v, t = box(0.96, 0.07, 0.38, 0.015)
    model.add('stone', xform(place((0.0, 0.035, 0.0)), v), t, crease=30.0)
    v, t = box(0.90, 0.14, 0.34, 0.02)
    model.add('stone', xform(place((0.0, 0.14, 0.0)), v), t, crease=30.0)
    v, t = box(0.78, 0.90, 0.16, 0.02)
    model.add('stone', xform(place((0.0, 0.55, 0.0)), v), t, crease=30.0)
    v, t = lathe([(0.35, -0.08), (0.39, -0.055), (0.39, 0.055), (0.35, 0.08)], 16)
    model.add('stone', xform(place((0.0, 0.95, 0.0), rot=(90.0, 0.0, 0.0)), v), t,
              crease=35.0)
    v, t = box(0.075, 0.52, 0.035)
    model.add('inset', xform(place((0.0, 0.58, 0.082)), v), t, crease=25.0)
    v, t = box(0.27, 0.075, 0.035)
    model.add('inset', xform(place((0.0, 0.66, 0.082)), v), t, crease=25.0)
    v, t = box(0.60, 0.03, 0.03)
    model.add('inset', xform(place((0.0, 0.24, 0.082)), v), t, crease=25.0)
    return model


def build_headstone_b():
    """Pointed gothic arch headstone, 0.88 x 1.27 x 0.32 m."""
    model = Model('headstone_b', 'headstone_b')
    _stone_set(model, 'headstone_b', (0.285, 0.29, 0.325), 0.88)
    model.material('inset', (0.085, 0.088, 0.10), 0.95, surface=0)

    v, t = box(0.94, 0.07, 0.36, 0.015)
    model.add('stone', xform(place((0.0, 0.035, 0.0)), v), t, crease=30.0)
    v, t = box(0.88, 0.14, 0.32, 0.02)
    model.add('stone', xform(place((0.0, 0.14, 0.0)), v), t, crease=30.0)
    v, t = box(0.66, 0.72, 0.15, 0.02)
    model.add('stone', xform(place((0.0, 0.50, 0.0)), v), t, crease=30.0)
    arch = [(-0.33, 0.0), (0.33, 0.0), (0.33, 0.16), (0.24, 0.34), (0.0, 0.50),
            (-0.24, 0.34), (-0.33, 0.16)]
    v, t = extrude(arch, 0.15)
    model.add('stone', xform(place((0.0, 0.78, 0.0)), v), t, crease=30.0)
    v, t = box(0.065, 0.44, 0.03)
    model.add('inset', xform(place((0.0, 0.54, 0.078)), v), t, crease=25.0)
    v, t = box(0.22, 0.065, 0.03)
    model.add('inset', xform(place((0.0, 0.62, 0.078)), v), t, crease=25.0)
    v, t = box(0.50, 0.03, 0.03)
    model.add('inset', xform(place((0.0, 0.24, 0.078)), v), t, crease=25.0)
    return model


def build_cross():
    """Celtic cross on a mossy plinth, 0.68 x 1.56 x 0.46 m."""
    model = Model('cross', 'cross')
    _stone_set(model, 'cross', (0.30, 0.305, 0.34), 0.90)
    model.material('moss', (0.13, 0.155, 0.10), 0.95, surface=12, tex='stone_detail')

    v, t = box(0.46, 0.16, 0.46, 0.03)
    model.add('moss', xform(place((0.0, 0.08, 0.0)), v), t, crease=30.0)
    v, t = box(0.30, 0.10, 0.30, 0.02)
    model.add('stone', xform(place((0.0, 0.21, 0.0)), v), t, crease=30.0)
    v, t = box(0.17, 1.30, 0.15, 0.02)
    model.add('stone', xform(place((0.0, 0.90, 0.0)), v), t, crease=30.0)
    v, t = box(0.68, 0.16, 0.14, 0.02)
    model.add('stone', xform(place((0.0, 1.20, 0.0)), v), t, crease=30.0)
    v, t = torus(0.235, 0.048, 20, 6)
    model.add('stone', xform(place((0.0, 1.20, 0.0), rot=(90.0, 0.0, 0.0)), v), t,
              crease=50.0)
    v, t = cone(0.09, 0.10, 4)
    model.add('stone', xform(place((0.0, 1.55, 0.0), rot=(0.0, 45.0, 0.0)), v), t,
              crease=30.0)
    return model


def build_tree():
    """Dead gnarled tree, 2.1 x 5.3 x 2.0 m, deterministic branching."""
    model = Model('tree', 'tree')
    model.material('wood', (0.18, 0.138, 0.108), 0.95, surface=13, tex='wood_detail')
    model.material('woodDark', (0.10, 0.078, 0.062), 0.96, surface=13,
                   tex='wood_detail')
    rng = random.Random(7)

    def branch(base, direction, length, radius, depth):
        d = normalize(np.array(direction, dtype=float))
        end = np.array(base, dtype=float) + d * length
        mid = (np.array(base, dtype=float) + end) * 0.5
        mat = 'wood' if depth > 0 else 'woodDark'
        seg = 7 if depth >= 2 else 5
        radius = max(radius, 0.040)
        v, t = tube([base, tuple(mid), tuple(end)],
                    [radius, radius * 0.84, radius * 0.60], seg)
        model.add(mat, v, t, crease=50.0)
        if depth <= 0:
            return
        for _ in range(rng.randint(2, 3)):
            yaw = rng.uniform(0.0, 2.0 * PI)
            tilt = rng.uniform(0.35, 0.75)
            nd = np.array([math.sin(tilt) * math.cos(yaw), math.cos(tilt),
                           math.sin(tilt) * math.sin(yaw)])
            nd = normalize(d * 0.35 + nd)
            branch(tuple(end), tuple(nd), length * rng.uniform(0.58, 0.72),
                   radius * 0.58, depth - 1)

    branch((0.0, 0.0, 0.0), (0.05, 1.0, 0.03), 2.30, 0.25, 3)
    for i in range(4):
        a = 2.0 * PI * i / 4.0 + 0.4
        v, t = tube([(0.0, 0.30, 0.0), (math.cos(a) * 0.32, 0.10, math.sin(a) * 0.32),
                     (math.cos(a) * 0.62, 0.0, math.sin(a) * 0.62)],
                    [0.15, 0.11, 0.05], 6)
        model.add('woodDark', v, t, crease=50.0)
    return model


def build_crypt():
    """Squat mausoleum, 3.10 x 1.68 x 2.70 m (matches the legacy footprint)."""
    model = Model('crypt', 'crypt')
    _stone_set(model, 'crypt', (0.30, 0.305, 0.34), 0.90)
    model.material('stoneLight', (0.40, 0.40, 0.42), 0.86, surface=12,
                   tex='stone_detail')
    model.material('void', (0.045, 0.05, 0.06), 1.00, surface=0)

    v, t = box(3.10, 0.22, 2.40, 0.04)
    model.add('stone', xform(place((0.0, 0.11, 0.0)), v), t, crease=30.0)
    v, t = box(2.40, 0.95, 1.80, 0.04)
    model.add('stone', xform(place((0.0, 0.695, 0.0)), v), t, crease=30.0)
    v, t = lathe([(1.77, 1.17), (0.0, 1.68)], 4, cap_bottom=True, cap_top=False)
    model.add('stone', xform(place(rot=(0.0, 45.0, 0.0), scale=(1.0, 1.0, 0.76)), v),
              t, crease=30.0)
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            v, t = cylinder(0.115, 0.10, 0.95, 8)
            model.add('stoneLight', xform(place((sx * 1.12, 0.695, sz * 0.82)), v),
                      t, crease=45.0)
            v, t = box(0.30, 0.14, 0.30, 0.03)
            model.add('stoneLight', xform(place((sx * 1.12, 1.10, sz * 0.82)), v), t,
                      crease=30.0)
    # door: dark opening, frame and an arched head
    v, t = box(0.82, 0.72, 0.10)
    model.add('void', xform(place((0.0, 0.58, 0.905)), v), t, crease=25.0)
    v, t = lathe([(0.41, -0.05), (0.41, 0.05)], 12)
    model.add('void', xform(place((0.0, 0.94, 0.905), rot=(90.0, 0.0, 0.0)), v), t,
              crease=30.0)
    for s in (-1.0, 1.0):
        v, t = box(0.12, 0.86, 0.14, 0.02)
        model.add('stoneLight', xform(place((s * 0.50, 0.65, 0.92)), v), t,
                  crease=30.0)
    v, t = box(1.16, 0.12, 0.16, 0.02)
    model.add('stoneLight', xform(place((0.0, 1.12, 0.92)), v), t, crease=30.0)
    # steps and a small gable cross
    v, t = box(0.55, 0.16, 0.35, 0.02)
    model.add('stoneLight', xform(place((0.0, 0.08, 1.32)), v), t, crease=30.0)
    v, t = box(0.45, 0.12, 0.28, 0.02)
    model.add('stoneLight', xform(place((0.0, 0.22, 1.24)), v), t, crease=30.0)
    v, t = box(0.07, 0.34, 0.07)
    model.add('stoneLight', xform(place((0.0, 1.46, 1.02)), v), t, crease=30.0)
    v, t = box(0.22, 0.07, 0.07)
    model.add('stoneLight', xform(place((0.0, 1.52, 1.02)), v), t, crease=30.0)
    return model


def build_fence():
    """Wrought iron fence section, 2.74 x 1.46 x 0.14 m."""
    model = Model('fence', 'fence')
    model.material('iron', (0.16, 0.155, 0.15), 0.85, surface=14, tex='metal_detail')
    model.material('rust', (0.24, 0.14, 0.09), 0.95, surface=14, tex='metal_detail')

    for y, h in ((0.56, 0.06), (1.04, 0.05)):
        v, t = box(2.60, h, 0.05)
        model.add('iron', xform(place((0.0, y, 0.0)), v), t, crease=30.0)
    for i in range(7):
        x = -1.20 + i * 0.40
        v, t = box(0.045, 1.18, 0.045)
        model.add('iron', xform(place((x, 0.60, 0.0)), v), t, crease=30.0)
        v, t = cone(0.05, 0.17, 4)
        model.add('iron', xform(place((x, 1.19, 0.0), rot=(0.0, 45.0, 0.0)), v), t,
                  crease=30.0)
        v, t = cone(0.05, 0.10, 4)
        model.add('iron', xform(place((x, 0.80, 0.0), rot=(0.0, 45.0, 0.0)), v), t,
                  crease=30.0)
        v, t = cone(0.05, 0.10, 4)
        model.add('iron', xform(place((x, 0.80, 0.0), rot=(180.0, 45.0, 0.0)), v), t,
                  crease=30.0)
    for s in (-1.0, 1.0):
        v, t = box(0.10, 1.36, 0.10, 0.012)
        model.add('rust', xform(place((s * 1.30, 0.68, 0.0)), v), t, crease=30.0)
        v, t = sphere(0.075, 8, 5)
        model.add('rust', xform(place((s * 1.30, 1.38, 0.0)), v), t, crease=50.0)
    return model


def build_obelisk():
    """Tapered obelisk with a pyramidion and rubble, 0.86 x 2.52 x 0.86 m."""
    model = Model('obelisk', 'obelisk')
    _stone_set(model, 'obelisk', (0.30, 0.305, 0.34), 0.90)
    model.material('break', (0.20, 0.19, 0.19), 0.95, surface=12, tex='stone_detail')

    v, t = box(0.86, 0.28, 0.86, 0.03)
    model.add('stone', xform(place((0.0, 0.14, 0.0)), v), t, crease=30.0)
    v, t = box(0.62, 0.16, 0.62, 0.02)
    model.add('stone', xform(place((0.0, 0.36, 0.0)), v), t, crease=30.0)
    v, t = lathe([(0.27, 0.44), (0.155, 2.16), (0.0, 2.40)], 4, cap_bottom=True,
                 cap_top=False)
    model.add('stone', xform(place(rot=(0.0, 45.0, 0.0)), v), t, crease=30.0)
    v, t = box(0.26, 0.07, 0.24, 0.01)
    model.add('break', xform(place((0.01, 2.38, 0.02), rot=(0.20, 0.10, 0.0)), v), t,
              crease=30.0)
    for (x, z, a, sx, sy, sz) in ((0.62, 0.34, 0.55, 0.26, 0.20, 0.40),
                                  (-0.55, 0.42, 1.20, 0.22, 0.14, 0.26),
                                  (0.30, -0.62, 2.10, 0.22, 0.14, 0.26)):
        v, t = box(sx, sy, sz)
        model.add('stone', xform(place((x, sy * 0.5, z), rot=(0.10, a, 0.12)), v), t,
                  crease=30.0)
    return model


def build_lantern():
    """Stone lantern with an emissive flame, 0.54 x 1.49 x 0.54 m."""
    model = Model('lantern', 'lantern')
    _stone_set(model, 'lantern', (0.30, 0.305, 0.34), 0.90)
    model.material('stoneLight', (0.40, 0.40, 0.42), 0.86, surface=12,
                   tex='stone_detail')
    model.material('flame', (0.95, 0.62, 0.24), 0.40, surface=0, emissive=2.0,
                   tex='crystal_detail')

    v, t = box(0.54, 0.14, 0.54, 0.03)
    model.add('stone', xform(place((0.0, 0.07, 0.0)), v), t, crease=30.0)
    v, t = cylinder(0.10, 0.085, 0.55, 8)
    model.add('stone', xform(place((0.0, 0.42, 0.0)), v), t, crease=45.0)
    v, t = box(0.40, 0.06, 0.40, 0.02)
    model.add('stoneLight', xform(place((0.0, 0.72, 0.0)), v), t, crease=30.0)
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            v, t = box(0.06, 0.30, 0.06)
            model.add('stone', xform(place((sx * 0.17, 0.90, sz * 0.17)), v), t,
                      crease=30.0)
    v, t = box(0.16, 0.20, 0.16)
    model.add('flame', xform(place((0.0, 0.88, 0.0), rot=(0.0, 45.0, 0.0)), v), t,
              crease=25.0)
    v, t = lathe([(0.37, 1.05), (0.0, 1.30)], 4, cap_bottom=True, cap_top=False)
    model.add('stone', xform(place(rot=(0.0, 45.0, 0.0)), v), t, crease=30.0)
    v, t = box(0.10, 0.10, 0.10)
    model.add('stone', xform(place((0.0, 1.34, 0.0), rot=(0.0, 45.0, 0.0)), v), t,
              crease=30.0)
    v, t = sphere(0.06, 8, 5)
    model.add('stoneLight', xform(place((0.0, 1.43, 0.0)), v), t, crease=50.0)
    return model


def build_pillar():
    """Gothic column with rune bands, 0.96 x 2.87 x 0.96 m."""
    model = Model('pillar', 'pillar')
    _stone_set(model, 'pillar', (0.30, 0.305, 0.34), 0.90)
    model.material('rune', (0.46, 0.45, 0.42), 0.80, surface=0, tex='rune_detail')

    v, t = box(0.96, 0.28, 0.96, 0.04)
    model.add('stone', xform(place((0.0, 0.14, 0.0)), v), t, crease=30.0)
    v, t = box(0.80, 0.14, 0.80, 0.03)
    model.add('stone', xform(place((0.0, 0.35, 0.0)), v), t, crease=30.0)
    v, t = torus(0.32, 0.055, 16, 6)
    model.add('stone', xform(place((0.0, 0.46, 0.0)), v), t, crease=50.0)
    v, t = lathe([(0.31, 0.42), (0.265, 2.45)], 12, cap_bottom=True, cap_top=True)
    model.add('stone', xform(place(), v), t, crease=40.0)
    for y in (0.72, 1.42, 2.10):
        v, t = lathe([(0.325, y - 0.045), (0.325, y + 0.045)], 12, cap_bottom=True,
                     cap_top=True)
        model.add('rune', xform(place(), v), t, crease=35.0)
    v, t = torus(0.30, 0.05, 16, 6)
    model.add('stone', xform(place((0.0, 2.48, 0.0)), v), t, crease=50.0)
    v, t = box(0.88, 0.18, 0.88, 0.04)
    model.add('stone', xform(place((0.0, 2.62, 0.0)), v), t, crease=30.0)
    v, t = box(0.62, 0.16, 0.62, 0.03)
    model.add('stone', xform(place((0.0, 2.79, 0.0)), v), t, crease=30.0)
    for sx in (-1.0, 1.0):
        for sz in (-1.0, 1.0):
            v, t = sphere(0.055, 6, 4)
            model.add('rune', xform(place((sx * 0.30, 2.70, sz * 0.30)), v), t,
                      crease=50.0)
    return model


def build_pillar_broken():
    """Broken column with rubble, 1.50 x 1.78 x 1.36 m."""
    model = Model('pillar_broken', 'pillar_broken')
    _stone_set(model, 'pillar_broken', (0.295, 0.30, 0.335), 0.90)
    model.material('rune', (0.44, 0.43, 0.40), 0.82, surface=0, tex='rune_detail')
    model.material('break', (0.19, 0.185, 0.185), 0.95, surface=12,
                   tex='stone_detail')

    v, t = box(0.96, 0.28, 0.96, 0.04)
    model.add('stone', xform(place((0.0, 0.14, 0.0)), v), t, crease=30.0)
    v, t = box(0.80, 0.14, 0.80, 0.03)
    model.add('stone', xform(place((0.0, 0.35, 0.0)), v), t, crease=30.0)
    v, t = lathe([(0.31, 0.42), (0.255, 1.50)], 12, cap_bottom=True, cap_top=True)
    model.add('stone', xform(place(), v), t, crease=40.0)
    v, t = lathe([(0.322, 0.655), (0.322, 0.745)], 12, cap_bottom=True, cap_top=True)
    model.add('rune', xform(place(), v), t, crease=35.0)
    # jagged break on top
    for (x, y, z, a, sx, sy, sz) in ((0.0, 1.52, 0.0, 0.10, 0.34, 0.16, 0.30),
                                     (0.05, 1.64, 0.03, 0.18, 0.26, 0.22, 0.24),
                                     (-0.14, 1.58, -0.10, 0.30, 0.14, 0.18, 0.13)):
        v, t = box(sx, sy, sz)
        model.add('break', xform(place((x, y, z), rot=(a, 0.20, 0.05)), v), t,
                  crease=30.0)
    for (x, z, a, sx, sy, sz) in ((0.62, 0.28, 0.40, 0.22, 0.14, 0.26),
                                  (-0.55, 0.42, 1.20, 0.22, 0.14, 0.26),
                                  (0.30, -0.62, 2.10, 0.22, 0.14, 0.26)):
        v, t = box(sx, sy, sz)
        model.add('stone', xform(place((x, 0.07, z), rot=(0.10, a, 0.12)), v), t,
                  crease=30.0)
    return model


def build_ritual_pylon():
    """Ritual pylon v2: chamfered stepped plinth, blade fins, faceted crystal.

    Same footprint and apex height as the legacy prop (the collider and the FX
    crystal anchor depend on them) but with chamfers, tapered fins and a rune
    band per fin.  Four colour groups, 150-400 triangles, and the manifest
    carries the S1 metadata (surface / emissive / tex).
    """
    model = Model('ritual_pylon', 'ritual_pylon')
    model.material('stone', STONE_DARK, 0.92, surface=12, tex='stone_detail')
    model.material('stoneLight', STONE_LIGHT, 0.86, surface=12, tex='stone_detail')
    model.material('rune', RUNE_CYAN, 0.50, surface=0, emissive=1.6,
                   tex='rune_detail')
    model.material('crystal', SOUL_CYAN, 0.25, surface=0, emissive=2.2,
                   tex='crystal_detail')

    # stepped plinth, chamfered so the silhouette loses its "box" read
    v, t = box(1.60, 0.28, 1.60, 0.045)
    model.add('stone', xform(T(0, 0.14, 0), v), t, crease=30.0)
    v, t = box(1.22, 0.20, 1.22, 0.035)
    model.add('stoneLight', xform(T(0, 0.38, 0), v), t, crease=30.0)
    v, t = box(0.88, 0.34, 0.88)
    model.add('stone', xform(T(0, 0.65, 0), v), t, crease=30.0)
    v, t = box(0.62, 0.10, 0.62)
    model.add('stoneLight', xform(T(0, 0.87, 0), v), t, crease=30.0)

    # three tapered fins cradle the spire; each carries a glowing rune band
    fin = [(0.02, 0.92), (0.58, 0.92), (0.63, 1.58), (0.31, 2.40), (0.02, 2.56)]
    for i in range(3):
        a = 2.0 * PI * i / 3.0 + 0.3
        m = R('y', math.degrees(a) - 90.0)
        v, t = extrude(fin, 0.22)
        model.add('stone', xform(m, v), t, crease=30.0)
        v, t = box(0.30, 0.07, 0.27)
        model.add('rune', xform(T(0.50, 1.14, 0.0) @ m, v), t, crease=30.0)
        v, t = box(0.24, 0.05, 0.25)
        model.add('rune', xform(T(0.44, 2.02, 0.0) @ m, v), t, crease=30.0)

    # collar under the crystal
    v, t = box(0.74, 0.16, 0.74, 0.03)
    model.add('stoneLight', xform(T(0, 2.50, 0), v), t, crease=30.0)
    v, t = box(0.56, 0.12, 0.56)
    model.add('stone', xform(T(0, 2.63, 0), v), t, crease=30.0)

    # faceted crystal spire, apex at 3.63 m like the legacy prop
    v, t = lathe([(0.30, 2.68), (0.34, 2.86), (0.22, 3.28), (0.0, 3.63)], 6,
                 cap_bottom=True, cap_top=False)
    model.add('crystal', xform(R('y', 30.0), v), t, crease=25.0)
    for i in range(3):
        a = 2.0 * PI * i / 3.0 + 0.6
        m = R('x', 22.0) @ T(0.30, 2.64, 0.0) @ R('y', math.degrees(a))
        v, t = cone(0.10, 0.46, 4)
        model.add('crystal', xform(m, v), t, crease=25.0)
    return model


ASSETS = {
    'skull': (build_skull, 'Models/skull'),
    'ritual_pylon': (build_ritual_pylon, 'Models/props/ritual_pylon_v2'),
    'knight': (build_knight, 'Models/player_skinned_v2'),
    'warden': (build_warden, 'Models/warden_skinned'),
    'zombie': (build_zombie, 'Models/zombie_v2'),
    'lich': (build_lich, 'Models/lich_v2'),
    'boss': (build_boss, 'Models/boss_v2'),
    'headstone_a': (build_headstone_a, 'Models/props/headstone_a_v2'),
    'headstone_b': (build_headstone_b, 'Models/props/headstone_b_v2'),
    'cross': (build_cross, 'Models/props/cross_v2'),
    'tree': (build_tree, 'Models/props/tree_v2'),
    'crypt': (build_crypt, 'Models/props/crypt_v2'),
    'fence': (build_fence, 'Models/props/fence_v2'),
    'obelisk': (build_obelisk, 'Models/props/obelisk_v2'),
    'lantern': (build_lantern, 'Models/props/lantern_v2'),
    'pillar': (build_pillar, 'Models/props/pillar_v2'),
    'pillar_broken': (build_pillar_broken, 'Models/props/pillar_broken_v2'),
}

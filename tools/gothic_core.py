#!/usr/bin/env python3
"""Stylized Gothic Dark Fantasy asset factory for The Hollow Ring.

This generator writes the project's text mesh format *directly* (no Blender,
no GLB round-trip), which removes the failure modes of the legacy
tools/blender_assets.py -> tools/glb_to_model.py chain:

  * the converter merged colour groups quantised at 1/20 and dropped every
    group with fewer than 8 triangles,
  * glTF omits roughnessFactor when it is exactly 1.0, so such materials
    silently landed on the converter's 0.6 default,
  * animation clip names were a fixed list and CUBICSPLINE keys were resampled.

Everything here is deterministic and self-validating:

    python tools/gothic_assets.py --asset skull --out Models/skull
    python tools/gothic_assets.py --asset all
    python tools/gothic_assets.py --list

Conventions (identical to the runtime, see Common/d3dUtil.cpp):
  * model space is the game's: +X right, +Y up, +Z forward (left handed);
  * characters/props face +Z, the skull faces -Z (see plan T1);
  * manifest colours are the FINAL in-game albedo, textures only modulate;
  * bones are axis aligned: the inverse bind of a bone is a pure translation,
    so clips are authored as plain Euler rotations about the joint.
"""

import argparse
import json
import math
import os
import sys

import numpy as np

PI = math.pi
EPS = 1e-6


# --------------------------------------------------------------------------
# small linear algebra (row-vector convention, like DirectXMath)
# --------------------------------------------------------------------------

def T(x, y, z):
    m = np.eye(4)
    m[3, 0], m[3, 1], m[3, 2] = x, y, z
    return m


def S(sx, sy=None, sz=None):
    if sy is None:
        sy = sx
    if sz is None:
        sz = sx
    m = np.eye(4)
    m[0, 0], m[1, 1], m[2, 2] = sx, sy, sz
    return m


def R(axis, degrees):
    a = math.radians(degrees)
    c, s = math.cos(a), math.sin(a)
    m = np.eye(4)
    if axis == 'x':
        m[1, 1], m[1, 2], m[2, 1], m[2, 2] = c, s, -s, c
    elif axis == 'y':
        m[0, 0], m[0, 2], m[2, 0], m[2, 2] = c, -s, s, c
    else:
        m[0, 0], m[0, 1], m[1, 0], m[1, 1] = c, s, -s, c
    return m


def place(pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=(1.0, 1.0, 1.0)):
    """Scale -> rotate (X, then Y, then Z) -> translate, the safe way to place.

    Row-vector matrices apply left to right, so writing T @ R would rotate the
    already translated part around the world origin instead of its own centre.
    """
    m = S(*scale)
    if rot[0]:
        m = m @ R('x', rot[0])
    if rot[1]:
        m = m @ R('y', rot[1])
    if rot[2]:
        m = m @ R('z', rot[2])
    return m @ T(*pos)


def xform(m, verts):
    """Apply a row-vector matrix (DirectXMath style) to (N,3) points."""
    v = np.asarray(verts, dtype=float)
    return v @ m[:3, :3] + m[3, :3]


def normalize(v):
    v = np.asarray(v, dtype=float)
    n = np.linalg.norm(v, axis=-1, keepdims=True)
    n = np.where(n < EPS, 1.0, n)
    return v / n


def quat_mul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def quat_axis(axis, degrees):
    a = math.radians(degrees) * 0.5
    s = math.sin(a)
    return (axis[0] * s, axis[1] * s, axis[2] * s, math.cos(a))


def quat_euler(rx, ry, rz):
    """Blender-style XYZ euler: X is applied first, then Y, then Z."""
    q = quat_axis((1, 0, 0), rx)
    q = quat_mul(q, quat_axis((0, 1, 0), ry))
    q = quat_mul(q, quat_axis((0, 0, 1), rz))
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return tuple(c / n for c in q)


def smoothstep(e0, e1, x):
    t = np.clip((np.asarray(x, dtype=float) - e0) / (e1 - e0 + EPS), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def hash01(*keys):
    """Deterministic pseudo random in [0,1) from integer-ish keys."""
    out = 0.0
    for i, k in enumerate(keys):
        out += float(k) * (12.9898 + 78.233 * i)
    return (math.sin(out) * 43758.5453) % 1.0


# --------------------------------------------------------------------------
# primitives -> (verts (N,3), tris (M,3)) in local space, CCW outward
# --------------------------------------------------------------------------

def box(sx, sy, sz, bevel=0.0):
    hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
    if bevel <= 0.0:
        v = np.array([(-hx, -hy, -hz), (hx, -hy, -hz), (hx, hy, -hz), (-hx, hy, -hz),
                      (-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)])
        t = [(0, 3, 2), (0, 2, 1), (4, 5, 6), (4, 6, 7),
             (0, 1, 5), (0, 5, 4), (3, 7, 6), (3, 6, 2),
             (0, 4, 7), (0, 7, 3), (1, 2, 6), (1, 6, 5)]
        return v, np.array(t, dtype=int)
    b = min(bevel, hx * 0.9, hy * 0.9, hz * 0.9)
    # 24 vertices: every corner contributes three chamfer points.
    verts = []
    index = {}
    for cx in (-1, 1):
        for cy in (-1, 1):
            for cz in (-1, 1):
                for axis in range(3):
                    p = [cx * (hx - b), cy * (hy - b), cz * (hz - b)]
                    p[axis] = [cx * hx, cy * hy, cz * hz][axis]
                    index[(cx, cy, cz, axis)] = len(verts)
                    verts.append(tuple(p))
    tris = []

    def quad(a, b, c, d):
        tris.append((a, b, c))
        tris.append((a, c, d))

    # six main faces
    for axis in range(3):
        for sign in (-1, 1):
            u = (axis + 1) % 3
            w = (axis + 2) % 3
            corners = []
            for su, sw in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
                key = [0, 0, 0]
                key[axis] = sign
                key[u] = su
                key[w] = sw
                corners.append(index[(key[0], key[1], key[2], axis)])
            if sign > 0:
                quad(*corners)
            else:
                quad(*corners[::-1])
    # twelve edge chamfers
    for axis in range(3):
        u = (axis + 1) % 3
        w = (axis + 2) % 3
        for su in (-1, 1):
            for sw in (-1, 1):
                def key(sign_axis):
                    k = [0, 0, 0]
                    k[u] = su
                    k[w] = sw
                    k[axis] = sign_axis
                    return (k[0], k[1], k[2])
                a0 = index[key(-1) + (u,)]
                a1 = index[key(1) + (u,)]
                b0 = index[key(-1) + (w,)]
                b1 = index[key(1) + (w,)]
                if (su * sw) > 0:
                    quad(a0, b0, b1, a1)
                else:
                    quad(a0, a1, b1, b0)
    # eight corner triangles
    for cx in (-1, 1):
        for cy in (-1, 1):
            for cz in (-1, 1):
                a = index[(cx, cy, cz, 0)]
                b = index[(cx, cy, cz, 1)]
                c = index[(cx, cy, cz, 2)]
                if cx * cy * cz > 0:
                    tris.append((a, b, c))
                else:
                    tris.append((a, c, b))
    return np.array(verts), np.array(tris, dtype=int)


def lathe(profile, seg=12, cap_bottom=True, cap_top=True, arc=1.0):
    """Revolve (radius, y) profile points around +Y."""
    prof = [(float(r), float(y)) for r, y in profile]
    full = arc >= 0.999
    cols = seg if full else seg + 1
    verts = []
    for (r, y) in prof:
        for i in range(cols):
            a = 2.0 * PI * arc * i / seg
            verts.append((r * math.cos(a), y, r * math.sin(a)))
    tris = []
    rows = len(prof)
    for j in range(rows - 1):
        for i in range(seg):
            a = j * cols + i
            b = j * cols + (i + 1) % cols if full else j * cols + i + 1
            c = (j + 1) * cols + (i + 1) % cols if full else (j + 1) * cols + i + 1
            d = (j + 1) * cols + i
            tris.append((a, d, c))
            tris.append((a, c, b))
    if full:
        if cap_bottom and prof[0][0] > EPS:
            base = len(verts)
            verts.append((0.0, prof[0][1], 0.0))
            for i in range(seg):
                tris.append((base, i, (i + 1) % cols))
        if cap_top and prof[-1][0] > EPS:
            base = len(verts)
            verts.append((0.0, prof[-1][1], 0.0))
            top = (rows - 1) * cols
            for i in range(seg):
                tris.append((base, top + (i + 1) % cols, top + i))
    return np.array(verts), np.array(tris, dtype=int)


def cylinder(r1, r2, depth, seg=12, cap=True):
    return lathe([(r1, -depth * 0.5), (r2, depth * 0.5)], seg, cap, cap)


def cone(r, depth, seg=8, cap=True):
    return lathe([(r, 0.0), (0.0, depth)], seg, cap, False)


def sphere(r, u=12, v=8):
    verts = [(0.0, r, 0.0)]
    for iy in range(1, v):
        theta = PI * iy / v
        for ix in range(u):
            phi = 2.0 * PI * ix / u
            verts.append((r * math.sin(theta) * math.cos(phi),
                          r * math.cos(theta),
                          r * math.sin(theta) * math.sin(phi)))
    verts.append((0.0, -r, 0.0))
    tris = []
    for ix in range(u):
        tris.append((0, 1 + (ix + 1) % u, 1 + ix))
    for iy in range(v - 2):
        s0 = 1 + iy * u
        s1 = s0 + u
        for ix in range(u):
            a, b = s0 + ix, s0 + (ix + 1) % u
            c, d = s1 + (ix + 1) % u, s1 + ix
            tris.append((a, b, c))
            tris.append((a, c, d))
    last = len(verts) - 1
    s = 1 + (v - 2) * u
    for ix in range(u):
        tris.append((last, s + ix, s + (ix + 1) % u))
    return np.array(verts), np.array(tris, dtype=int)


def cube_sphere(n):
    """Unit sphere with a near uniform grid (6 * n * n * 2 triangles)."""
    verts = []
    faces = []
    for axis in range(3):
        for sign in (-1, 1):
            base = len(verts)
            for j in range(n + 1):
                for i in range(n + 1):
                    u = -1.0 + 2.0 * i / n
                    w = -1.0 + 2.0 * j / n
                    p = [0.0, 0.0, 0.0]
                    p[axis] = float(sign)
                    p[(axis + 1) % 3] = u
                    p[(axis + 2) % 3] = w
                    # tan-warp keeps the grid even once projected
                    p = [math.tan(c * PI / 4.0) if abs(c) <= 1.0 else c for c in p]
                    verts.append(tuple(normalize(np.array(p))))
            for j in range(n):
                for i in range(n):
                    a = base + j * (n + 1) + i
                    b = a + 1
                    c = a + (n + 1) + 1
                    d = a + (n + 1)
                    if sign > 0:
                        faces.append((a, b, c))
                        faces.append((a, c, d))
                    else:
                        faces.append((a, c, b))
                        faces.append((a, d, c))
    return np.array(verts), np.array(faces, dtype=int)


def torus(major, minor, seg=16, tube_seg=6):
    verts = []
    for i in range(seg):
        a = 2.0 * PI * i / seg
        for j in range(tube_seg):
            b = 2.0 * PI * j / tube_seg
            r = major + minor * math.cos(b)
            verts.append((r * math.cos(a), minor * math.sin(b), r * math.sin(a)))
    tris = []
    for i in range(seg):
        ni = (i + 1) % seg
        for j in range(tube_seg):
            nj = (j + 1) % tube_seg
            a = i * tube_seg + j
            b = ni * tube_seg + j
            c = ni * tube_seg + nj
            d = i * tube_seg + nj
            tris.append((a, b, c))
            tris.append((a, c, d))
    return np.array(verts), np.array(tris, dtype=int)


def tube(points, radii, seg=8, cap=True, squash=None):
    """Loft a ring along a polyline. radii: scalar, (K,) or (K,2)."""
    pts = np.asarray(points, dtype=float)
    k = len(pts)
    rad = np.asarray(radii, dtype=float)
    if rad.ndim == 0:
        rad = np.full((k, 2), float(rad))
    elif rad.ndim == 1:
        rad = np.stack([rad, rad], axis=1)
    sq = squash if squash is not None else np.ones((k, 2))

    tangents = np.zeros_like(pts)
    for i in range(k):
        a = pts[max(i - 1, 0)]
        b = pts[min(i + 1, k - 1)]
        tangents[i] = normalize(b - a)

    ref = np.array([0.0, 1.0, 0.0])
    if abs(np.dot(ref, tangents[0])) > 0.9:
        ref = np.array([1.0, 0.0, 0.0])
    normal = normalize(np.cross(ref, tangents[0]))
    verts = []
    for i in range(k):
        if i > 0:
            # parallel transport
            normal = normalize(normal - tangents[i] * np.dot(normal, tangents[i]))
        binormal = np.cross(tangents[i], normal)
        for j in range(seg):
            a = 2.0 * PI * j / seg
            offset = (normal * math.cos(a) * rad[i][0] * sq[i][0]
                      + binormal * math.sin(a) * rad[i][1] * sq[i][1])
            verts.append(tuple(pts[i] + offset))
    tris = []
    for i in range(k - 1):
        for j in range(seg):
            a = i * seg + j
            b = i * seg + (j + 1) % seg
            c = (i + 1) * seg + (j + 1) % seg
            d = (i + 1) * seg + j
            tris.append((a, b, c))
            tris.append((a, c, d))
    if cap:
        base = len(verts)
        verts.append(tuple(pts[0]))
        for j in range(seg):
            tris.append((base, (j + 1) % seg, j))
        base = len(verts)
        verts.append(tuple(pts[-1]))
        last = (k - 1) * seg
        for j in range(seg):
            tris.append((base, last + j, last + (j + 1) % seg))
    return np.array(verts), np.array(tris, dtype=int)


def _ear_clip(poly):
    """Triangulate a simple CCW polygon given as (N,2)."""
    idx = list(range(len(poly)))
    tris = []
    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        ear = None
        for i in range(len(idx)):
            a, b, c = idx[i - 1], idx[i], idx[(i + 1) % len(idx)]
            pa, pb, pc = poly[a], poly[b], poly[c]
            cross = ((pb[0] - pa[0]) * (pc[1] - pa[1])
                     - (pb[1] - pa[1]) * (pc[0] - pa[0]))
            if cross <= 1e-12:
                continue
            inside = False
            for j in idx:
                if j in (a, b, c):
                    continue
                p = poly[j]
                d1 = ((pb[0] - pa[0]) * (p[1] - pa[1]) - (pb[1] - pa[1]) * (p[0] - pa[0]))
                d2 = ((pc[0] - pb[0]) * (p[1] - pb[1]) - (pc[1] - pb[1]) * (p[0] - pb[0]))
                d3 = ((pa[0] - pc[0]) * (p[1] - pc[1]) - (pa[1] - pc[1]) * (p[0] - pc[0]))
                if d1 >= 0 and d2 >= 0 and d3 >= 0:
                    inside = True
                    break
            if not inside:
                ear = (a, b, c)
                break
        if ear is None:
            break
        tris.append(ear)
        idx.remove(ear[1])
    if len(idx) == 3:
        tris.append(tuple(idx))
    return tris


def extrude(poly, depth, bevel=0.0):
    """Prism from a CCW 2D polygon in the XY plane, extruded along +Z."""
    poly = np.asarray(poly, dtype=float)
    n = len(poly)
    z0, z1 = -depth * 0.5, depth * 0.5
    if bevel > 0.0:
        centre = poly.mean(axis=0)
        inner = centre + (poly - centre) * (1.0 - bevel / max(np.abs(poly - centre).max(), EPS))
        front = [(p[0], p[1], z1) for p in poly]
        back = [(p[0], p[1], z0) for p in poly]
        front_in = [(p[0], p[1], z1 - bevel) for p in inner]
        back_in = [(p[0], p[1], z0 + bevel) for p in inner]
        verts = front_in + back_in + front + back
        tris = []
        cap_f = _ear_clip(inner)
        for a, b, c in cap_f:
            tris.append((a, b, c))
            tris.append((n + a, n + c, n + b))
        for i in range(n):
            j = (i + 1) % n
            # side wall
            tris.append((2 * n + i, 2 * n + j, 3 * n + j))
            tris.append((2 * n + i, 3 * n + j, 3 * n + i))
            # front bevel
            tris.append((i, j, 2 * n + j))
            tris.append((i, 2 * n + j, 2 * n + i))
            # back bevel
            tris.append((n + i, 3 * n + j, n + j))
            tris.append((n + i, 3 * n + i, 3 * n + j))
        return np.array(verts), np.array(tris, dtype=int)
    verts = [(p[0], p[1], z1) for p in poly] + [(p[0], p[1], z0) for p in poly]
    tris = []
    for a, b, c in _ear_clip(poly):
        tris.append((a, b, c))
        tris.append((n + a, n + c, n + b))
    for i in range(n):
        j = (i + 1) % n
        tris.append((i, j, n + j))
        tris.append((i, n + j, n + i))
    return np.array(verts), np.array(tris, dtype=int)


def merge(*parts):
    verts, tris, base = [], [], 0
    for v, t in parts:
        verts.append(np.asarray(v, dtype=float))
        tris.append(np.asarray(t, dtype=int) + base)
        base += len(v)
    return np.concatenate(verts), np.concatenate(tris)


def flipped(verts, tris):
    return np.asarray(verts, dtype=float).copy(), np.asarray(tris, dtype=int)[:, ::-1].copy()


def mirrored(verts, tris):
    v = np.asarray(verts, dtype=float).copy()
    v[:, 0] *= -1.0
    return flipped(v, tris)


# --------------------------------------------------------------------------
# signed distance field modelling + surface nets
# --------------------------------------------------------------------------

def sd_sphere(p, c, r):
    return np.linalg.norm(p - np.asarray(c, dtype=float), axis=1) - r


def sd_ellipsoid(p, c, r, rot=None):
    r = np.asarray(r, dtype=float)
    q = p - np.asarray(c, dtype=float)
    if rot is not None:
        q = q @ np.asarray(rot, dtype=float).T
    q = q / r
    k0 = np.linalg.norm(q, axis=1)
    k1 = np.linalg.norm(q / r, axis=1)
    return k0 * (k0 - 1.0) / np.maximum(k1, 1e-9)


def sd_box(p, c, half, radius=0.0, rot=None):
    q = p - np.asarray(c, dtype=float)
    if rot is not None:
        q = q @ np.asarray(rot, dtype=float).T
    q = np.abs(q) - (np.asarray(half, dtype=float) - radius)
    outside = np.linalg.norm(np.maximum(q, 0.0), axis=1)
    inside = np.minimum(np.max(q, axis=1), 0.0)
    return outside + inside - radius


def sd_capsule(p, a, b, r):
    a = np.asarray(a, dtype=float)
    b = np.asarray(b, dtype=float)
    pa = p - a
    ba = b - a
    h = np.clip((pa @ ba) / max(float(ba @ ba), 1e-9), 0.0, 1.0)
    return np.linalg.norm(pa - h[:, None] * ba, axis=1) - r


def smin(a, b, k):
    """Polynomial smooth union."""
    h = np.clip(0.5 + 0.5 * (b - a) / max(k, 1e-6), 0.0, 1.0)
    return b + (a - b) * h - k * h * (1.0 - h)


def smax(a, b, k):
    return -smin(-a, -b, k)


def surface_nets(sdf, xs, ys, zs, relax=2):
    """Naive surface nets over a (possibly non uniform) tensor grid.

    Returns (verts, tris, normals).  Normals come from the SDF gradient, so
    the shading is smooth and independent of the tessellation.
    """
    nx, ny, nz = len(xs), len(ys), len(zs)
    grid = np.stack(np.meshgrid(xs, ys, zs, indexing='ij'), axis=-1).reshape(-1, 3)
    val = sdf(grid).reshape(nx, ny, nz)

    sign = val < 0.0
    cell_sign = sign[:-1, :-1, :-1].astype(np.int8)
    counts = np.zeros((nx - 1, ny - 1, nz - 1), dtype=np.int8)
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                counts += sign[dx:nx - 1 + dx, dy:ny - 1 + dy, dz:nz - 1 + dz]
    active = (counts > 0) & (counts < 8)

    cell_index = -np.ones(active.shape, dtype=np.int64)
    cells = np.argwhere(active)
    cell_index[active] = np.arange(len(cells))

    # vertex = mean of the edge crossings inside the cell
    # accumulate over the 12 cell edges
    verts = np.zeros((len(cells), 3))
    weight = np.zeros(len(cells))
    edges = []
    for axis in range(3):
        u = (axis + 1) % 3
        w = (axis + 2) % 3
        for a in (0, 1):
            for b in (0, 1):
                o = [0, 0, 0]
                o[u] = a
                o[w] = b
                edges.append((axis, tuple(o)))
    for axis, offset in edges:
        p0 = np.array(offset)
        p1 = p0.copy()
        p1[axis] = 1
        ci, cj, ck = cells[:, 0] + p0[0], cells[:, 1] + p0[1], cells[:, 2] + p0[2]
        v0 = val[ci, cj, ck]
        v1 = val[ci + (p1[0] - p0[0]), cj + (p1[1] - p0[1]), ck + (p1[2] - p0[2])]
        cross = (v0 < 0.0) != (v1 < 0.0)
        if not cross.any():
            continue
        t = v0[cross] / (v0[cross] - v1[cross])
        t = np.clip(t, 0.0, 1.0)
        c0 = np.stack([xs[ci[cross]], ys[cj[cross]], zs[ck[cross]]], axis=1)
        c1 = np.stack([xs[ci[cross] + (p1[0] - p0[0])],
                       ys[cj[cross] + (p1[1] - p0[1])],
                       zs[ck[cross] + (p1[2] - p0[2])]], axis=1)
        verts[cross] += c0 + (c1 - c0) * t[:, None]
        weight[cross] += 1.0
    verts /= np.maximum(weight, 1.0)[:, None]

    # project the vertices back onto the iso surface
    for _ in range(relax):
        d = sdf(verts)
        g = sdf_gradient(sdf, verts)
        glen = np.linalg.norm(g, axis=1)
        ok = glen > 1e-6
        verts[ok] -= (d[ok] / glen[ok])[:, None] * normalize(g[ok])

    normals = normalize(sdf_gradient(sdf, verts))

    # quads: one per sign changing grid edge shared by four cells
    tris = []
    for axis in range(3):
        u = (axis + 1) % 3
        w = (axis + 2) % 3
        shape = [nx, ny, nz]
        for i in range(shape[axis] - 1):
            for j in range(1, shape[u] - 1):
                for k in range(1, shape[w] - 1):
                    idx0 = [0, 0, 0]
                    idx1 = [0, 0, 0]
                    idx0[axis] = i
                    idx1[axis] = i + 1
                    idx0[u] = idx1[u] = j
                    idx0[w] = idx1[w] = k
                    a = val[idx0[0], idx0[1], idx0[2]]
                    b = val[idx1[0], idx1[1], idx1[2]]
                    if (a < 0.0) == (b < 0.0):
                        continue
                    quad_cells = []
                    for (du, dw) in ((0, 0), (1, 0), (1, 1), (0, 1)):
                        c = [0, 0, 0]
                        c[axis] = i
                        c[u] = j - 1 + du
                        c[w] = k - 1 + dw
                        quad_cells.append(int(cell_index[c[0], c[1], c[2]]))
                    if min(quad_cells) < 0:
                        continue
                    tris.append((quad_cells[0], quad_cells[1], quad_cells[2]))
                    tris.append((quad_cells[0], quad_cells[2], quad_cells[3]))
    tris = np.array(tris, dtype=int).reshape(-1, 3)
    if len(tris):
        p0, p1, p2 = verts[tris[:, 0]], verts[tris[:, 1]], verts[tris[:, 2]]
        fn = np.cross(p1 - p0, p2 - p0)
        ref = normals[tris[:, 0]] + normals[tris[:, 1]] + normals[tris[:, 2]]
        flip = np.einsum('ij,ij->i', fn, ref) < 0.0
        tris[flip] = tris[flip][:, ::-1]
    return verts, tris, normals


def sdf_gradient(sdf, p, eps=0.02):
    g = np.zeros_like(p)
    for axis in range(3):
        off = np.zeros(3)
        off[axis] = eps
        g[:, axis] = (sdf(p + off) - sdf(p - off)) / (2.0 * eps)
    return g


# --------------------------------------------------------------------------
# normals: crease-angle smoothing with vertex splitting
# --------------------------------------------------------------------------

def compute_normals(verts, tris, crease_deg=35.0):
    """Return (verts, normals, tris) with hard edges split per crease angle."""
    v = np.asarray(verts, dtype=float)
    t = np.asarray(tris, dtype=int)
    if len(t) == 0:
        return v, np.zeros_like(v), t

    p0, p1, p2 = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
    fn = np.cross(p1 - p0, p2 - p0)
    area = np.linalg.norm(fn, axis=1)
    keep = area > 1e-10
    if not keep.all():
        t = t[keep]
        p0, p1, p2 = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
        fn = np.cross(p1 - p0, p2 - p0)
        area = np.linalg.norm(fn, axis=1)
        if len(t) == 0:
            return v, np.zeros_like(v), t
    fn_unit = fn / area[:, None]

    # corner angles (weighting by angle avoids sliver bias)
    def corner_angle(a, b, c):
        u = normalize(b - a)
        w = normalize(c - a)
        return np.arccos(np.clip(np.einsum('ij,ij->i', u, w), -1.0, 1.0))

    ang = np.zeros((len(t), 3))
    ang[:, 0] = corner_angle(p0, p1, p2)
    ang[:, 1] = corner_angle(p1, p2, p0)
    ang[:, 2] = corner_angle(p2, p0, p1)

    welded = np.round(v / 1e-4).astype(np.int64)
    _, inv = np.unique(welded, axis=0, return_inverse=True)
    inv = inv.reshape(-1)

    adjacency = {}
    for ti in range(len(t)):
        for c in range(3):
            adjacency.setdefault(int(inv[t[ti, c]]), []).append((ti, c))

    cos_crease = math.cos(math.radians(max(0.0, min(180.0, crease_deg))))
    corner_normals = np.zeros((len(t), 3, 3))
    for ti in range(len(t)):
        for c in range(3):
            acc = np.zeros(3)
            ref = fn_unit[ti]
            for (tj, cj) in adjacency[int(inv[t[ti, c]])]:
                if tj == ti:
                    continue
                if float(np.dot(ref, fn_unit[tj])) >= cos_crease:
                    acc += fn_unit[tj] * ang[tj, cj]
            if not acc.any():
                acc = ref
            corner_normals[ti, c] = normalize(acc)

    cos_merge = math.cos(math.radians(6.0))
    clusters = {}
    out_v, out_n, remap = [], [], np.zeros((len(t), 3), dtype=int)
    for ti in range(len(t)):
        for c in range(3):
            vid = int(inv[t[ti, c]])
            n = corner_normals[ti, c]
            bucket = clusters.setdefault(vid, [])
            idx = None
            for rep, existing in bucket:
                if float(np.dot(rep, n)) >= cos_merge:
                    idx = existing
                    break
            if idx is None:
                idx = len(out_v)
                out_v.append(v[t[ti, c]])
                out_n.append(n)
                bucket.append((n, idx))
            remap[ti, c] = idx
    return (np.array(out_v), np.array(out_n),
            remap.astype(int))


def orient_outward(verts, tris):
    """Flip the winding of a closed chunk whose signed volume is negative.

    The game rasteriser culls back faces (D3D12_CULL_MODE_BACK) and the
    runtime expects right-handed outward winding - the same convention as
    Common/MeshGen.cpp and Models/skull.txt.  Open or non manifold chunks are
    left exactly as authored.
    """
    v = np.asarray(verts, dtype=float)
    t = np.asarray(tris, dtype=int)
    if len(t) == 0:
        return t
    key = np.round(v / 1e-4).astype(np.int64)
    _, inv = np.unique(key, axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    edges = {}
    for a, b, c in inv[t]:
        for e in ((int(a), int(b)), (int(b), int(c)), (int(c), int(a))):
            edges[e] = edges.get(e, 0) + 1
    for (a, b), n in edges.items():
        if edges.get((b, a), 0) != n:
            return t
    p0, p1, p2 = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
    volume = float(np.einsum('ij,ij->i', p0, np.cross(p1, p2)).sum())
    return t[:, ::-1].copy() if volume < 0.0 else t


def signed_volume(verts, tris):
    v = np.asarray(verts, dtype=float)
    t = np.asarray(tris, dtype=int)
    if len(t) == 0:
        return 0.0
    p0, p1, p2 = v[t[:, 0]], v[t[:, 1]], v[t[:, 2]]
    return float(np.einsum('ij,ij->i', p0, np.cross(p1, p2)).sum() / 6.0)


# --------------------------------------------------------------------------
# model container
# --------------------------------------------------------------------------

class Chunk(object):
    __slots__ = ('verts', 'tris', 'weights', 'crease', 'normals')

    def __init__(self, verts, tris, weights, crease, normals=None):
        self.verts = verts
        self.tris = tris
        self.weights = weights
        self.crease = crease
        self.normals = normals


class Model(object):
    def __init__(self, name, prefix, skinned=False):
        self.name = name
        self.prefix = prefix
        self.skinned = skinned
        self.materials = {}
        self.order = []
        self.chunks = {}
        self.bones = []           # (name, parent, (x, y, z))
        self.bone_index = {}
        self.clips = []           # (name, duration, keys)

    # -- materials ---------------------------------------------------------
    def material(self, name, rgb, roughness, surface=None, emissive=0.0, tex=None):
        self.materials[name] = {
            'rgb': tuple(float(c) for c in rgb),
            'roughness': float(roughness),
            'surface': surface,
            'emissive': float(emissive),
            'tex': tex,
        }
        if name not in self.order:
            self.order.append(name)
        self.chunks.setdefault(name, [])

    # -- skeleton ----------------------------------------------------------
    def bone(self, name, parent, head):
        self.bone_index[name] = len(self.bones)
        self.bones.append((name, parent, tuple(float(c) for c in head)))

    def clip(self, name, duration, keys):
        self.clips.append((name, float(duration), keys))

    # -- geometry ----------------------------------------------------------
    def add(self, mat, verts, tris, bone=None, weights=None, crease=35.0, mirror=False,
            normals=None):
        """weights: None+bone -> rigid; dict -> same for all; callable(pos)->list."""
        v = np.asarray(verts, dtype=float)
        t = orient_outward(v, np.asarray(tris, dtype=int))
        if len(t) == 0:
            return
        if weights is None:
            w = [{bone: 1.0} if bone else {} for _ in range(len(v))]
        elif isinstance(weights, dict):
            w = [dict(weights) for _ in range(len(v))]
        else:
            w = weights(v)
        n = None if normals is None else np.asarray(normals, dtype=float)
        self.chunks.setdefault(mat, []).append(Chunk(v, t, w, crease, n))
        if mirror:
            mv, mt = mirrored(v, t)
            mn = None
            if n is not None:
                mn = n.copy()
                mn[:, 0] *= -1.0
            mw = []
            for d in w:
                swapped = {}
                for k, val in d.items():
                    if k.endswith('.L'):
                        k = k[:-2] + '.R'
                    elif k.endswith('.R'):
                        k = k[:-2] + '.L'
                    swapped[k] = val
                mw.append(swapped)
            self.chunks.setdefault(mat, []).append(Chunk(mv, mt, mw, crease, mn))

    # -- finalisation ------------------------------------------------------
    def transform(self, m):
        """Apply a matrix to every chunk (and to the rest joints)."""
        for chunks in self.chunks.values():
            for ch in chunks:
                ch.verts = xform(m, ch.verts)
        self.bones = [(n, p, tuple(xform(m, [head])[0])) for (n, p, head) in self.bones]

    def groups(self):
        """-> list of dict(mat, verts, normals, tris, weights)."""
        out = []
        for name in self.order:
            chunks = self.chunks.get(name, [])
            if not chunks:
                continue
            vs, ns, ts, ws = [], [], [], []
            base = 0
            for ch in chunks:
                if ch.normals is not None:
                    cv, cn, ct = ch.verts, ch.normals, np.asarray(ch.tris, dtype=int)
                else:
                    cv, cn, ct = compute_normals(ch.verts, ch.tris, ch.crease)
                if len(ct) == 0:
                    continue
                # weights follow the welded source vertex
                welded = np.round(ch.verts / 1e-4).astype(np.int64)
                _, inv = np.unique(welded, axis=0, return_inverse=True)
                inv = inv.reshape(-1)
                source = {}
                for i, wid in enumerate(inv):
                    source.setdefault(int(wid), ch.weights[i])
                cw = []
                for i in range(len(cv)):
                    key = tuple(np.round(cv[i] / 1e-4).astype(np.int64))
                    cw.append(source.get(key, {}))
                # fall back to nearest source vertex when a split moved the key
                for i in range(len(cv)):
                    if not cw[i]:
                        d = np.linalg.norm(ch.verts - cv[i], axis=1)
                        cw[i] = ch.weights[int(np.argmin(d))]
                vs.append(cv)
                ns.append(cn)
                ts.append(ct + base)
                ws.extend(cw)
                base += len(cv)
            if not vs:
                continue
            out.append({'mat': name,
                        'verts': np.concatenate(vs),
                        'normals': np.concatenate(ns),
                        'tris': np.concatenate(ts),
                        'weights': ws})
        return out

    def stats(self):
        groups = self.groups()
        tris = sum(len(g['tris']) for g in groups)
        verts = sum(len(g['verts']) for g in groups)
        return groups, verts, tris

    # -- output ------------------------------------------------------------
    def write(self, out_dir, meta=True):
        os.makedirs(out_dir, exist_ok=True)
        groups, verts, tris = self.stats()
        for old in os.listdir(out_dir):
            if old.startswith(self.prefix + '_') and old.endswith('.txt'):
                os.remove(os.path.join(out_dir, old))
        manifest = []
        for i, g in enumerate(groups):
            fname = '%s_%02d.txt' % (self.prefix, i)
            path = os.path.join(out_dir, fname)
            if self.skinned:
                write_skinned(path, g['verts'], g['normals'], g['tris'], g['weights'],
                              self.bone_index)
            else:
                write_static(path, g['verts'], g['normals'], g['tris'])
            m = self.materials[g['mat']]
            cols = ['%s %.3f %.3f %.3f %.3f' % (fname, m['rgb'][0], m['rgb'][1],
                                                 m['rgb'][2], m['roughness'])]
            if m['surface'] is not None:
                cols.append('surface=%d' % m['surface'])
            if m['emissive'] > 0.0:
                cols.append('emissive=%.2f' % m['emissive'])
            if m['tex']:
                cols.append('tex=%s' % m['tex'])
            manifest.append(' '.join(cols))
        with open(os.path.join(out_dir, 'manifest.txt'), 'w', encoding='utf-8') as f:
            f.write('# file diffuseR diffuseG diffuseB roughness'
                    ' [surface=<id>] [emissive=<strength>] [tex=<name>]\n')
            f.write('\n'.join(manifest))
            f.write('\n')
        if meta:
            payload = {'asset': self.name, 'prefix': self.prefix,
                       'skinned': self.skinned,
                       'materials': {k: {kk: vv for kk, vv in v.items()}
                                     for k, v in self.materials.items()},
                       'groups': [{'file': '%s_%02d.txt' % (self.prefix, i),
                                   'material': g['mat'],
                                   'triangles': int(len(g['tris'])),
                                   'vertices': int(len(g['verts']))}
                                  for i, g in enumerate(groups)]}
            with open(os.path.join(out_dir, self.prefix + '.meta.json'), 'w',
                      encoding='utf-8') as f:
                json.dump(payload, f, indent=2, sort_keys=True)
                f.write('\n')
        if self.skinned:
            write_rig(os.path.join(out_dir, self.prefix + '_rig.txt'),
                      self.bones, self.clips)
        return groups, verts, tris


def write_static(path, verts, normals, tris):
    with open(path, 'w', encoding='utf-8') as f:
        f.write('VertexCount: %d\n' % len(verts))
        f.write('TriangleCount: %d\n' % len(tris))
        f.write('VertexList (pos, normal)\n{\n')
        for p, n in zip(verts, normals):
            f.write('\t%.6f %.6f %.6f %.6f %.6f %.6f\n'
                    % (p[0], p[1], p[2], n[0], n[1], n[2]))
        f.write('}\nTriangleList\n{\n')
        for a, b, c in tris:
            f.write('\t%d %d %d\n' % (a, b, c))
        f.write('}\n')


def pack_weights(weights, bone_index):
    """Runtime stores three weights and derives the fourth as 1 - sum."""
    items = sorted(((w, bone_index[k]) for k, w in weights.items() if w > 1e-4),
                   key=lambda kv: -kv[0])[:4]
    if not items:
        return (1.0, 0.0, 0.0, 0.0), (0, 0, 0, 0)
    total = sum(w for w, _ in items) or 1.0
    items = [(w / total, j) for w, j in items]
    while len(items) < 4:
        items.append((0.0, items[0][1]))
    w0, w1, w2, w3 = items[0][0], items[1][0], items[2][0], items[3][0]
    if w3 > 0.0:
        # keep the remainder on the fourth joint
        return (w0, w1, w2, w3), (items[0][1], items[1][1], items[2][1], items[3][1])
    return (w0, w1, w2, 0.0), (items[0][1], items[1][1], items[2][1], 0)


def write_skinned(path, verts, normals, tris, weights, bone_index):
    with open(path, 'w', encoding='utf-8') as f:
        f.write('VertexCount: %d\n' % len(verts))
        f.write('TriangleCount: %d\n' % len(tris))
        f.write('SkinCount: 4\n')
        f.write('VertexList (pos, normal, weights, joints)\n{\n')
        for p, n, w in zip(verts, normals, weights):
            wv, jv = pack_weights(w, bone_index)
            f.write('\t%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %d %d %d %d\n'
                    % (p[0], p[1], p[2], n[0], n[1], n[2],
                       wv[0], wv[1], wv[2], wv[3], jv[0], jv[1], jv[2], jv[3]))
        f.write('}\nTriangleList\n{\n')
        for a, b, c in tris:
            f.write('\t%d %d %d\n' % (a, b, c))
        f.write('}\n')


def write_rig(path, bones, clips):
    """Bones are axis aligned: inverse bind = translation(-head)."""
    heads = {name: np.array(head, dtype=float) for name, _p, head in bones}
    with open(path, 'w', encoding='utf-8') as f:
        f.write('BoneCount: %d\n' % len(bones))
        f.write('Bones\n{\n')
        for i, (name, parent, head) in enumerate(bones):
            m = np.eye(4)
            m[3, :3] = -heads[name]
            flat = ' '.join('%.6f' % v for row in m for v in row)
            f.write('\t%d %d %s\n' % (i, -1 if parent is None else
                                      [b[0] for b in bones].index(parent), flat))
        f.write('}\n')
        f.write('ClipCount: %d\n' % len(clips))
        for clip_name, duration, keys in clips:
            f.write('Clip %s\n{\n' % clip_name)
            times = sorted({0.0, duration} | {round(k[0], 6) for k in keys})
            for i, (name, parent, head) in enumerate(bones):
                rest = heads[name] - (heads[parent] if parent else np.zeros(3))
                pose_at = {}
                for (t, pose) in keys:
                    pose_at[round(t, 6)] = pose
                rows = []
                for t in times:
                    pose = pose_at.get(round(t, 6), {})
                    rot = pose.get(name, (0.0, 0.0, 0.0))
                    off = pose.get(name + '#pos', (0.0, 0.0, 0.0))
                    q = quat_euler(*rot)
                    rows.append((t, rest[0] + off[0], rest[1] + off[1], rest[2] + off[2],
                                 1.0, 1.0, 1.0, q[0], q[1], q[2], q[3]))
                f.write('\tBone %d Keys: %d\n\t{\n' % (i, len(rows)))
                for row in rows:
                    f.write('\t\t' + ' '.join('%.6f' % v for v in row) + '\n')
                f.write('\t}\n')
            f.write('}\n')


# --------------------------------------------------------------------------
# shared palette (final in-game albedo, see plan 2.1)
# --------------------------------------------------------------------------

BONE = (0.55, 0.52, 0.42)
BONE_DARK = (0.20, 0.19, 0.16)
STEEL = (0.42, 0.45, 0.52)
STEEL_DARK = (0.17, 0.18, 0.21)
GOLD = (0.66, 0.50, 0.20)
BLADE = (0.75, 0.78, 0.83)
CLOTH_RED = (0.38, 0.085, 0.075)
LEATHER = (0.22, 0.15, 0.10)
VOID = (0.02, 0.02, 0.025)
STONE = (0.30, 0.305, 0.34)
STONE_DARK = (0.115, 0.12, 0.14)
STONE_LIGHT = (0.22, 0.225, 0.25)
SOUL_CYAN = (0.35, 0.90, 0.95)
RUNE_CYAN = (0.10, 0.35, 0.40)
EMBER = (0.95, 0.38, 0.12)

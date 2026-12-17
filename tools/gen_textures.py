#!/usr/bin/env python3
"""Procedural modulation textures for The Hollow Ring (plan 3.4.2 / D5).

Every texture is a single linear R8G8B8A8 tile that the three-plane sampler
in BasicLit will modulate with - it never replaces the manifest colour:

    R  brightness modulation, mean 0.5   -> albedo.rgb *= R * 2.0
    G  roughness offset,   mean 0.5     -> roughness += (G - 0.5) * 0.30
    B  height (reserved for the later normal map stage)
    A  1

All patterns are generated from periodic noise so the tiles wrap seamlessly.

    python tools/gen_textures.py                 # writes Textures/*.png
    python tools/gen_textures.py --size 1024     # higher resolution
    python tools/gen_textures.py --check         # validate the tiles only
"""

import argparse
import os
import sys

import numpy as np
from PIL import Image

DEFAULT_SIZE = 512


# --------------------------------------------------------------------------
# periodic noise helpers
# --------------------------------------------------------------------------

def value_noise(size, period, rng):
    """Tileable value noise: `period` lattice cells across the tile."""
    lattice = rng.random((period, period))
    t = np.arange(size) * (period / float(size))
    i0 = np.floor(t).astype(int)
    f = t - i0
    f = f * f * (3.0 - 2.0 * f)
    i1 = (i0 + 1) % period
    i0 = i0 % period
    a = lattice[np.ix_(i0, i0)]
    b = lattice[np.ix_(i1, i0)]
    c = lattice[np.ix_(i0, i1)]
    d = lattice[np.ix_(i1, i1)]
    fx = f[:, None]
    fy = f[None, :]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def fbm(size, base_period, octaves, rng, gain=0.5):
    total = np.zeros((size, size))
    amp = 1.0
    norm = 0.0
    period = base_period
    for _ in range(octaves):
        if period > size // 2:
            break
        total += amp * value_noise(size, period, rng)
        norm += amp
        amp *= gain
        period *= 2
    return total / max(norm, 1e-6)


def worley(size, cells, rng):
    """Tileable cellular noise: (F1, F2 - F1) with `cells` cells per tile."""
    pts = rng.random((cells, cells, 2))
    coords = np.arange(size) * (cells / float(size))
    gx, gy = np.meshgrid(coords, coords, indexing='ij')
    cx = np.floor(gx).astype(int)
    cy = np.floor(gy).astype(int)
    f1 = np.full((size, size), 1e9)
    f2 = np.full((size, size), 1e9)
    for dx in (-1, 0, 1):
        for dy in (-1, 0, 1):
            nx = (cx + dx) % cells
            ny = (cy + dy) % cells
            px = pts[nx, ny, 0] + (cx + dx)
            py = pts[nx, ny, 1] + (cy + dy)
            d = np.hypot(gx - px, gy - py)
            closer = d < f1
            f2 = np.where(closer, f1, np.minimum(f2, d))
            f1 = np.where(closer, d, f1)
    return f1, f2 - f1


def ridged(size, base_period, octaves, rng):
    total = np.zeros((size, size))
    amp = 1.0
    norm = 0.0
    period = base_period
    for _ in range(octaves):
        if period > size // 2:
            break
        n = value_noise(size, period, rng)
        total += amp * (1.0 - np.abs(n * 2.0 - 1.0))
        norm += amp
        amp *= 0.5
        period *= 2
    return total / max(norm, 1e-6)


def remap(value, lo, hi):
    return np.clip((value - lo) / (hi - lo + 1e-9), 0.0, 1.0)


def normalise_mean(value, mean=0.5, span=0.25, gain=1.0):
    """Centre the field on `mean` and soft-limit it to +-span.

    The shader multiplies albedo by R * 2.0, so the tile must stay inside
    [0.25, 0.75]: tanh keeps the extremes bounded while preserving the shape.
    """
    z = (value - value.mean()) / max(float(value.std()), 1e-6)
    out = mean + span * np.tanh(z * gain)
    return np.clip(out - (out.mean() - mean), mean - span, mean + span)


def pack(brightness, roughness, height):
    size = brightness.shape[0]
    out = np.zeros((size, size, 4))
    out[..., 0] = np.clip(brightness, 0.0, 1.0)
    out[..., 1] = np.clip(roughness, 0.0, 1.0)
    out[..., 2] = np.clip(height, 0.0, 1.0)
    out[..., 3] = 1.0
    return out


# --------------------------------------------------------------------------
# the seven modulation tiles
# --------------------------------------------------------------------------

def stone_detail(size, rng):
    """Weathered stone: fbm mottling, cellular cracks, pits."""
    mottling = fbm(size, 4, 6, rng)
    _, edge = worley(size, 7, rng)
    cracks = 1.0 - remap(edge, 0.0, 0.085)
    cracks *= 0.55 + 0.45 * fbm(size, 8, 3, rng)
    pits = remap(fbm(size, 24, 3, rng), 0.62, 0.80)
    height = 0.55 + 0.35 * (mottling - 0.5) - 0.45 * cracks - 0.25 * pits
    brightness = normalise_mean(mottling - 0.38 * cracks - 0.22 * pits, 0.5, 0.25, 1.15)
    roughness = normalise_mean(0.5 + 0.35 * cracks + 0.25 * pits
                               - 0.20 * (mottling - 0.5), 0.5, 0.30, 1.0)
    return pack(brightness, roughness, height)


def rune_detail(size, rng):
    """Carved rune bands: grooves along U with worn edges."""
    coords = (np.arange(size) + 0.5) / float(size)
    v = coords[:, None]
    bands = np.zeros((size, size))
    for centre, width, depth in ((0.18, 0.055, 1.0), (0.50, 0.075, 1.0),
                                 (0.82, 0.055, 0.85)):
        band = 1.0 - remap(np.abs(v - centre), width * 0.45, width)
        bands = np.maximum(bands, band * depth)
    # short vertical cuts break the bands into glyph-like blocks
    cuts = np.zeros((size, size))
    for i in range(6):
        u0 = (i + 0.5) / 6.0
        w = 0.018
        col = 1.0 - remap(np.abs(coords[None, :] - u0), w * 0.4, w)
        cuts = np.maximum(cuts, col)
    mask = np.clip(bands * (0.55 + 0.45 * cuts), 0.0, 1.0)
    wear = fbm(size, 6, 5, rng)
    mask *= 0.55 + 0.45 * wear
    height = 0.62 - 0.50 * mask + 0.12 * (wear - 0.5)
    brightness = normalise_mean(0.5 - 0.42 * mask + 0.18 * (wear - 0.5), 0.5, 0.25, 1.1)
    roughness = normalise_mean(0.5 + 0.30 * mask - 0.18 * (wear - 0.5), 0.5, 0.30, 1.0)
    return pack(brightness, roughness, height)


def crystal_detail(size, rng):
    """Crystal interior: directional striations and a few fracture planes."""
    coords = (np.arange(size) + 0.5) / float(size)
    striation = np.zeros((size, size))
    for (fx, fy, amp) in ((3, 1, 1.0), (7, 3, 0.55), (13, 5, 0.30)):
        phase = rng.random() * 6.283
        wave = np.sin((coords[None, :] * fx + coords[:, None] * fy) * 6.283 + phase)
        striation += amp * wave
    striation = striation / 1.85
    f1, edge = worley(size, 5, rng)
    fractures = 1.0 - remap(edge, 0.0, 0.05)
    glow = fbm(size, 5, 4, rng)
    height = 0.5 + 0.25 * striation - 0.30 * fractures
    brightness = normalise_mean(0.5 + 0.20 * striation + 0.22 * (glow - 0.5)
                                - 0.25 * fractures, 0.5, 0.25, 1.1)
    roughness = normalise_mean(0.5 - 0.22 * striation + 0.35 * fractures, 0.5, 0.30, 1.0)
    return pack(brightness, roughness, height)


def metal_detail(size, rng):
    """Brushed steel: long streaks, scratches and edge wear."""
    streaks = np.zeros((size, size))
    for period, amp in ((64, 1.0), (128, 0.6), (256, 0.35)):
        lattice = rng.random((period, 1))
        t = np.arange(size) * (period / float(size))
        i0 = np.floor(t).astype(int)
        f = t - i0
        i1 = (i0 + 1) % period
        line = lattice[i0 % period, 0] * (1 - f) + lattice[i1 % period, 0] * f
        streaks += amp * np.repeat(line[:, None], size, axis=1)
    streaks /= 1.95
    scratches = np.zeros((size, size))
    coords = (np.arange(size) + 0.5) / float(size)
    for _ in range(14):
        u0, v0 = rng.random(), rng.random()
        ang = rng.uniform(-0.5, 0.5)
        width = rng.uniform(0.0025, 0.006)
        su = ((coords[None, :] - u0 + 0.5) % 1.0) - 0.5
        sv = ((coords[:, None] - v0 + 0.5) % 1.0) - 0.5
        line = np.abs(su * np.cos(ang) + sv * np.sin(ang))
        along = np.abs(-su * np.sin(ang) + sv * np.cos(ang))
        scratches = np.maximum(scratches,
                               (1.0 - remap(line, width * 0.3, width))
                               * (1.0 - remap(along, 0.05, 0.16)))
    wear = fbm(size, 6, 5, rng)
    height = 0.5 + 0.22 * (streaks - 0.5) - 0.30 * scratches
    brightness = normalise_mean(0.5 + 0.26 * (streaks - 0.5) + 0.20 * (wear - 0.5)
                                + 0.22 * scratches, 0.5, 0.25, 1.15)
    roughness = normalise_mean(0.5 + 0.30 * (wear - 0.5) - 0.30 * scratches
                               + 0.12 * (streaks - 0.5), 0.5, 0.30, 1.0)
    return pack(brightness, roughness, height)


def cloth_detail(size, rng):
    """Woven cloth: over/under threads plus fibre noise."""
    threads = 32
    coords = (np.arange(size) + 0.5) / float(size) * threads
    warp = np.sin(coords[None, :] * np.pi * 2.0)
    weft = np.sin(coords[:, None] * np.pi * 2.0)
    checker = np.sign(np.sin(coords[None, :] * np.pi) * np.sin(coords[:, None] * np.pi))
    weave = 0.5 + 0.5 * (warp * weft * 0.5 + 0.5 * checker)
    fibre = fbm(size, 48, 3, rng)
    blotch = fbm(size, 5, 4, rng)
    height = 0.35 + 0.45 * weave + 0.15 * (fibre - 0.5)
    brightness = normalise_mean(0.5 + 0.24 * (weave - 0.5) + 0.14 * (fibre - 0.5)
                                + 0.18 * (blotch - 0.5), 0.5, 0.25, 1.2)
    roughness = normalise_mean(0.5 - 0.14 * (weave - 0.5) + 0.22 * (blotch - 0.5), 0.5, 0.30, 1.0)
    return pack(brightness, roughness, height)


def bone_detail(size, rng):
    """Old bone: pores, yellowing blotches and hairline cracks."""
    blotch = fbm(size, 4, 6, rng)
    pores = remap(fbm(size, 32, 2, rng), 0.66, 0.86)
    _, edge = worley(size, 9, rng)
    cracks = (1.0 - remap(edge, 0.0, 0.04)) * remap(fbm(size, 6, 3, rng), 0.45, 0.75)
    grain = fbm(size, 16, 4, rng)
    height = 0.6 + 0.25 * (blotch - 0.5) - 0.35 * pores - 0.30 * cracks
    brightness = normalise_mean(0.5 + 0.24 * (blotch - 0.5) - 0.30 * pores
                                - 0.26 * cracks + 0.10 * (grain - 0.5), 0.5, 0.25, 1.2)
    roughness = normalise_mean(0.5 + 0.28 * pores + 0.25 * cracks
                               - 0.18 * (blotch - 0.5), 0.5, 0.30, 1.0)
    return pack(brightness, roughness, height)


def wood_detail(size, rng):
    """Dead wood: grain along V with knots and weathering."""
    coords = (np.arange(size) + 0.5) / float(size)
    warp = fbm(size, 3, 4, rng)
    rings = np.sin((coords[None, :] * 9.0 + warp * 3.2) * 6.283)
    grain = 0.5 + 0.5 * rings
    fine = np.zeros((size, size))
    lattice = rng.random((64, 1))
    t = np.arange(size) * (64.0 / size)
    i0 = np.floor(t).astype(int)
    f = t - i0
    line = lattice[i0 % 64, 0] * (1 - f) + lattice[(i0 + 1) % 64, 0] * f
    fine += np.repeat(line[:, None], size, axis=1)
    knots = np.zeros((size, size))
    for _ in range(3):
        u0, v0 = rng.random(), rng.random()
        du = np.abs(((coords[None, :] - u0 + 0.5) % 1.0) - 0.5)
        dv = np.abs(((coords[:, None] - v0 + 0.5) % 1.0) - 0.5)
        knots = np.maximum(knots, 1.0 - remap(np.hypot(du * 1.6, dv), 0.02, 0.07))
    height = 0.5 + 0.30 * (grain - 0.5) + 0.15 * (fine - 0.5) - 0.30 * knots
    brightness = normalise_mean(0.5 + 0.28 * (grain - 0.5) + 0.16 * (fine - 0.5)
                                - 0.30 * knots, 0.5, 0.25, 1.2)
    roughness = normalise_mean(0.5 + 0.20 * (1.0 - grain) + 0.25 * knots, 0.5, 0.30, 1.0)
    return pack(brightness, roughness, height)


TEXTURES = (
    ('stone_detail', stone_detail, 1001),
    ('rune_detail', rune_detail, 1002),
    ('crystal_detail', crystal_detail, 1003),
    ('metal_detail', metal_detail, 1004),
    ('cloth_detail', cloth_detail, 1005),
    ('bone_detail', bone_detail, 1006),
    ('wood_detail', wood_detail, 1007),
)


def seam_error(tile):
    """Seam step relative to the sharpest legitimate step inside the tile.

    Patterns with hard edges (weave, carved bands) have large neighbour steps
    everywhere, so the seam is compared with the 99th percentile instead of
    the mean; a genuinely non periodic tile still stands out clearly.
    """
    worst = 0.0
    for axis in (0, 1):
        diffs = np.abs(tile - np.roll(tile, 1, axis=axis))
        seam = np.abs(np.take(tile, 0, axis=axis) - np.take(tile, -1, axis=axis))
        ref = float(np.percentile(diffs, 99.0))
        worst = max(worst, float(seam.mean()) / max(ref, 1e-6))
    return worst


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', default='Textures')
    ap.add_argument('--size', type=int, default=DEFAULT_SIZE)
    ap.add_argument('--check', action='store_true', help='only validate, do not write')
    args = ap.parse_args()

    root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    out_dir = args.out if os.path.isabs(args.out) else os.path.join(root, args.out)
    if not args.check:
        os.makedirs(out_dir, exist_ok=True)

    ok = True
    for name, fn, seed in TEXTURES:
        rng = np.random.default_rng(seed)
        tile = fn(args.size, rng)
        r = tile[..., 0]
        g = tile[..., 1]
        seam = seam_error(tile[..., :3])
        problems = []
        if abs(r.mean() - 0.5) > 0.03:
            problems.append('R mean %.3f' % r.mean())
        if abs(g.mean() - 0.5) > 0.03:
            problems.append('G mean %.3f' % g.mean())
        if r.min() < 0.20 or r.max() > 0.80:
            problems.append('R range %.2f..%.2f' % (r.min(), r.max()))
        if seam > 1.6:
            problems.append('seam ratio %.2f' % seam)
        status = 'ok' if not problems else 'FAIL ' + ', '.join(problems)
        print('%-15s %dx%d  R mean %.3f [%.2f..%.2f]  G mean %.3f  seam %.2f  %s'
              % (name, args.size, args.size, r.mean(), r.min(), r.max(), g.mean(),
                 seam, status))
        if problems:
            ok = False
        if not args.check:
            path = os.path.join(out_dir, name + '.png')
            Image.fromarray((np.clip(tile, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8),
                            'RGBA').save(path, optimize=True)
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())

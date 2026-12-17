#!/usr/bin/env python3
"""Build the Stylized Gothic Dark Fantasy assets for The Hollow Ring.

    python tools/gothic_assets.py --list
    python tools/gothic_assets.py --asset skull
    python tools/gothic_assets.py --asset all

Each asset is written straight into the project's text mesh format
(Common/d3dUtil.cpp):  <prefix>_NN.txt colour groups + manifest.txt, plus
<prefix>_rig.txt for skinned assets and <prefix>.meta.json with the material
metadata that the S1 manifest columns will consume.

Library code lives in tools/gothic_core.py, the asset definitions in
tools/gothic_models.py.  Nothing here touches the game sources.
"""

import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from gothic_core import signed_volume  # noqa: E402
from gothic_models import ASSETS  # noqa: E402

MAX_BONES = 96
MIN_GROUP_TRIS = 8


def describe(name, model, out_dir, groups, verts, tris):
    print('%-16s -> %s' % (name, os.path.relpath(out_dir)))
    print('   groups=%d verts=%d tris=%d' % (len(groups), verts, tris))
    for i, g in enumerate(groups):
        m = model.materials[g['mat']]
        flags = []
        if m['surface'] is not None:
            flags.append('surface=%d' % m['surface'])
        if m['emissive'] > 0.0:
            flags.append('emissive=%.2f' % m['emissive'])
        if m['tex']:
            flags.append('tex=%s' % m['tex'])
        print('   [%02d] %-10s tris=%-5d rgb=(%.3f, %.3f, %.3f) rough=%.2f %s'
              % (i, g['mat'], len(g['tris']), m['rgb'][0], m['rgb'][1], m['rgb'][2],
                 m['roughness'], ' '.join(flags)))
        volume = signed_volume(g['verts'], g['tris'])
        if volume < 0.0:
            print('        ERROR: negative signed volume %.3f - the group is wound'
                  ' inside out and would be culled by the game' % volume)
        if len(g['tris']) < MIN_GROUP_TRIS:
            print('        warning: colour group below %d triangles' % MIN_GROUP_TRIS)
    if model.skinned:
        print('   bones=%d clips=%d' % (len(model.bones), len(model.clips)))
        for clip_name, duration, _keys in model.clips:
            print('      clip %-9s %.3fs' % (clip_name, duration))
        if len(model.bones) > MAX_BONES:
            print('   ERROR: %d bones exceeds the %d bone palette'
                  % (len(model.bones), MAX_BONES))
            return False
    lo = np.minimum.reduce([g['verts'].min(axis=0) for g in groups])
    hi = np.maximum.reduce([g['verts'].max(axis=0) for g in groups])
    print('   bbox (%.3f, %.3f, %.3f) .. (%.3f, %.3f, %.3f)'
          % (lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]))
    return True


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--asset', default='all',
                    help='asset name from --list, or "all"')
    ap.add_argument('--out', default=None,
                    help='override the output directory (single asset only)')
    ap.add_argument('--list', action='store_true', help='list asset names and targets')
    ap.add_argument('--no-meta', action='store_true', help='skip <prefix>.meta.json')
    args = ap.parse_args()

    if args.list:
        for name, (_builder, out_rel) in ASSETS.items():
            print('%-16s %s' % (name, out_rel))
        return 0

    root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
    if args.asset == 'all':
        targets = list(ASSETS)
    else:
        if args.asset not in ASSETS:
            print('unknown asset: %s (see --list)' % args.asset)
            return 2
        targets = [args.asset]
    if args.out and len(targets) > 1:
        print('--out only works with a single --asset')
        return 2

    ok = True
    for name in targets:
        builder, out_rel = ASSETS[name]
        model = builder()
        out_dir = args.out if args.out else os.path.join(root, out_rel)
        groups, verts, tris = model.write(out_dir, meta=not args.no_meta)
        if not describe(name, model, out_dir, groups, verts, tris):
            ok = False
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())

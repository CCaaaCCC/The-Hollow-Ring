#!/usr/bin/env python3
"""Read-only statistics / validation for The Hollow Ring text models.

The loader in Common/d3dUtil.cpp is the reference for the formats this tool
reads, so the checks below mirror exactly what the runtime requires:

    static part   VertexCount / TriangleCount / VertexList (pos, normal) /
                  TriangleList
    skinned part  ... plus SkinCount: 4 and (pos, normal, weights, joints)
    rig           BoneCount / Bones (index, parent, 16 inverse-bind floats) /
                  ClipCount / Clip <name> { Bone i Keys: n { t T S Q } }
    manifest      "<file> <r> <g> <b> <roughness>" (+ optional key=value columns)

Usage:
    python tools/model_stats.py Models/skull/skull_00.txt
    python tools/model_stats.py Models/player_skinned/manifest.txt --ascii
    python tools/model_stats.py Models/warden_skinned --rig warden_rig.txt

Exit code 0 means every hard runtime constraint passed.
"""

import argparse
import os
import sys

MAX_BONES = 96          # SkinnedCB in Shaders/SharedTypes.h
MAX_JOINT_INDEX = 255   # d3dUtil.cpp BuildSkinnedTxtModelGeometry


def _read_tokens(path):
    with open(path, 'r', encoding='utf-8') as f:
        return f.read().split()


class Part(object):
    def __init__(self, path):
        self.path = path
        self.skinned = False
        self.verts = []      # (x, y, z)
        self.normals = []
        self.weights = []    # (w0, w1, w2)
        self.joints = []     # (j0, j1, j2, j3)
        self.tris = []
        self.errors = []

    def load(self):
        t = _read_tokens(self.path)
        try:
            if t[0] != 'VertexCount:' or t[2] != 'TriangleCount:':
                raise ValueError('bad header')
            vcount = int(t[1])
            tcount = int(t[3])
            i = 4
            self.skinned = t[i] == 'SkinCount:'
            if self.skinned:
                if int(t[i + 1]) != 4:
                    raise ValueError('SkinCount must be 4')
                i += 2
                # VertexList (pos, normal, weights, joints) {
                i += 6
                stride = 14
            else:
                # VertexList (pos, normal) {
                i += 4
                stride = 6
            for k in range(vcount):
                b = i + k * stride
                self.verts.append((float(t[b]), float(t[b + 1]), float(t[b + 2])))
                self.normals.append((float(t[b + 3]), float(t[b + 4]), float(t[b + 5])))
                if self.skinned:
                    self.weights.append((float(t[b + 6]), float(t[b + 7]), float(t[b + 8])))
                    self.joints.append(tuple(int(v) for v in t[b + 10:b + 14]))
            i += vcount * stride
            # } TriangleList {
            if t[i] != '}' or t[i + 1] != 'TriangleList' or t[i + 2] != '{':
                raise ValueError('bad triangle header at token %d' % i)
            i += 3
            need = tcount * 3
            if len(t) - i < need:
                raise ValueError('triangle list truncated')
            vals = [int(v) for v in t[i:i + need]]
            self.tris = [tuple(vals[k:k + 3]) for k in range(0, need, 3)]
        except Exception as exc:                      # noqa: BLE001 - report and continue
            self.errors.append('parse: %s' % exc)
        return self

    # -- validation ---------------------------------------------------------
    def validate(self):
        if self.errors:
            return
        nv = len(self.verts)
        for a, b, c in self.tris:
            if a < 0 or b < 0 or c < 0 or a >= nv or b >= nv or c >= nv:
                self.errors.append('index out of range')
                break
        bad_n = 0
        for n in self.normals:
            length = (n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) ** 0.5
            if abs(length - 1.0) > 1e-3:
                bad_n += 1
        if bad_n:
            self.errors.append('%d non-unit normals' % bad_n)
        degen = 0
        for a, b, c in self.tris:
            p0, p1, p2 = self.verts[a], self.verts[b], self.verts[c]
            ux, uy, uz = p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]
            vx, vy, vz = p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]
            cx = uy * vz - uz * vy
            cy = uz * vx - ux * vz
            cz = ux * vy - uy * vx
            if (cx * cx + cy * cy + cz * cz) ** 0.5 < 1e-9:
                degen += 1
        if degen:
            self.errors.append('%d degenerate triangles' % degen)
        if self.skinned:
            for w in self.weights:
                if w[0] < -1e-4 or w[1] < -1e-4 or w[2] < -1e-4:
                    self.errors.append('negative weight')
                    break
                if w[0] + w[1] + w[2] > 1.0 + 1e-3:
                    self.errors.append('weights exceed 1.0')
                    break
            for j in self.joints:
                if min(j) < 0 or max(j) > MAX_JOINT_INDEX:
                    self.errors.append('joint index out of range')
                    break

    def bounds(self):
        xs = [v[0] for v in self.verts]
        ys = [v[1] for v in self.verts]
        zs = [v[2] for v in self.verts]
        return (min(xs), min(ys), min(zs)), (max(xs), max(ys), max(zs))

    def duplicate_positions(self):
        seen = set()
        dup = 0
        for v in self.verts:
            key = (round(v[0], 5), round(v[1], 5), round(v[2], 5))
            if key in seen:
                dup += 1
            else:
                seen.add(key)
        return dup

    def boundary_edges(self):
        counts = {}
        for a, b, c in self.tris:
            for e in ((a, b), (b, c), (c, a)):
                key = (min(e), max(e))
                counts[key] = counts.get(key, 0) + 1
        return sum(1 for v in counts.values() if v == 1)


def load_manifest(path):
    """Return [(file, (r, g, b), roughness, {key: value})]."""
    rows = []
    base = os.path.dirname(path)
    with open(path, 'r', encoding='utf-8') as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith('#'):
                continue
            cols = line.split()
            if len(cols) < 5:
                continue
            meta = {}
            for col in cols[5:]:
                if '=' in col:
                    key, value = col.split('=', 1)
                    meta[key] = value
            rows.append((os.path.join(base, cols[0]),
                         (float(cols[1]), float(cols[2]), float(cols[3])),
                         float(cols[4]), meta))
    return rows


def read_rig(path):
    t = _read_tokens(path)
    info = {'bones': 0, 'parents': [], 'clips': [], 'errors': []}
    try:
        if t[0] != 'BoneCount:':
            raise ValueError('bad rig header')
        n = int(t[1])
        info['bones'] = n
        i = 2
        if t[i] != 'Bones' or t[i + 1] != '{':
            raise ValueError('bad Bones block')
        i += 2
        for b in range(n):
            idx = int(t[i]); parent = int(t[i + 1])
            if idx != b:
                raise ValueError('bone index %d != %d' % (idx, b))
            if parent >= b:
                raise ValueError('bone %d parent %d not topological' % (b, parent))
            info['parents'].append(parent)
            i += 2 + 16
        if t[i] != '}':
            raise ValueError('bad Bones terminator')
        i += 1
        if t[i] != 'ClipCount:':
            raise ValueError('bad ClipCount')
        clips = int(t[i + 1])
        i += 2
        for _ in range(clips):
            if t[i] != 'Clip':
                raise ValueError('bad Clip token')
            name = t[i + 1]
            if t[i + 2] != '{':
                raise ValueError('bad clip brace')
            i += 3
            duration = 0.0
            keys = 0
            for b in range(n):
                if t[i] != 'Bone' or int(t[i + 1]) != b or t[i + 2] != 'Keys:':
                    raise ValueError('bad bone header in clip %s' % name)
                kcount = int(t[i + 3])
                if kcount < 2:
                    raise ValueError('clip %s bone %d has %d keys' % (name, b, kcount))
                if t[i + 4] != '{':
                    raise ValueError('bad key brace')
                i += 5
                for k in range(kcount):
                    duration = max(duration, float(t[i + k * 11]))
                i += kcount * 11
                keys += kcount
                if t[i] != '}':
                    raise ValueError('bad key terminator')
                i += 1
            if t[i] != '}':
                raise ValueError('bad clip terminator')
            i += 1
            info['clips'].append((name, duration, keys))
        if n > MAX_BONES:
            info['errors'].append('bone count %d exceeds %d' % (n, MAX_BONES))
    except Exception as exc:                          # noqa: BLE001
        info['errors'].append('rig parse: %s' % exc)
    return info


def ascii_views(parts, width=64, height=30):
    pts = [v for p in parts for v in p.verts]
    if not pts:
        return

    def view(a, b, title):
        lo_a = min(p[a] for p in pts); hi_a = max(p[a] for p in pts)
        lo_b = min(p[b] for p in pts); hi_b = max(p[b] for p in pts)
        grid = [[' '] * width for _ in range(height)]
        for p in pts:
            x = int((p[a] - lo_a) / (hi_a - lo_a + 1e-9) * (width - 1))
            y = int((p[b] - lo_b) / (hi_b - lo_b + 1e-9) * (height - 1))
            grid[height - 1 - y][x] = '#'
        print('--- %s  [%s %.2f..%.2f] x [%s %.2f..%.2f]'
              % (title, 'xyz'[a], lo_a, hi_a, 'xyz'[b], lo_b, hi_b))
        for row in grid:
            print(''.join(row))

    view(2, 1, 'side  Z->right, Y->up')
    view(0, 1, 'front X->right, Y->up')
    view(0, 2, 'top   X->right, Z->up')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('path', help='model .txt, manifest.txt or a directory')
    ap.add_argument('--rig', help='rig file (defaults to <prefix>_rig.txt next to the manifest)')
    ap.add_argument('--ascii', action='store_true', help='print three silhouette views')
    ap.add_argument('--quiet', action='store_true')
    args = ap.parse_args()

    path = args.path
    manifest = None
    rig_path = args.rig
    if os.path.isdir(path):
        manifest = os.path.join(path, 'manifest.txt')
    elif os.path.basename(path) == 'manifest.txt':
        manifest = path
    if manifest is not None and rig_path is None:
        base_dir = os.path.dirname(os.path.abspath(manifest))
        for name in sorted(os.listdir(base_dir)):
            if name.endswith('_rig.txt'):
                rig_path = os.path.join(base_dir, name)
                break

    parts = []
    errors = []
    if manifest is not None:
        if not os.path.exists(manifest):
            print('missing manifest: %s' % manifest)
            return 1
        rows = load_manifest(manifest)
        print('manifest: %s (%d colour groups)' % (manifest, len(rows)))
        for i, (f, color, rough, meta) in enumerate(rows):
            part = Part(f).load()
            part.validate()
            parts.append(part)
            lo, hi = part.bounds() if part.verts else ((0, 0, 0), (0, 0, 0))
            meta_txt = ' '.join('%s=%s' % kv for kv in sorted(meta.items()))
            print('  [%02d] %-28s v=%-6d t=%-6d rgb=(%.3f,%.3f,%.3f) rough=%.2f %s'
                  % (i, os.path.basename(f), len(part.verts), len(part.tris),
                     color[0], color[1], color[2], rough, meta_txt))
            if not args.quiet:
                print('       bbox (%.3f,%.3f,%.3f)..(%.3f,%.3f,%.3f) dup=%d boundary=%d'
                      % (lo[0], lo[1], lo[2], hi[0], hi[1], hi[2],
                         part.duplicate_positions(), part.boundary_edges()))
            for e in part.errors:
                errors.append('%s: %s' % (os.path.basename(f), e))
            if len(part.tris) < 8:
                errors.append('%s: only %d triangles (converter/loader drops < 8)'
                              % (os.path.basename(f), len(part.tris)))
    else:
        part = Part(path).load()
        part.validate()
        parts.append(part)
        lo, hi = part.bounds() if part.verts else ((0, 0, 0), (0, 0, 0))
        print('%s: v=%d t=%d skinned=%s' % (path, len(part.verts), len(part.tris), part.skinned))
        print('  bbox (%.3f,%.3f,%.3f)..(%.3f,%.3f,%.3f) size=(%.3f,%.3f,%.3f)'
              % (lo[0], lo[1], lo[2], hi[0], hi[1], hi[2],
                 hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]))
        print('  dup positions=%d boundary edges=%d'
              % (part.duplicate_positions(), part.boundary_edges()))
        for e in part.errors:
            errors.append('%s: %s' % (os.path.basename(path), e))

    if args.ascii:
        ascii_views(parts)

    if parts and all(p.skinned for p in parts):
        max_joint = max((max(j) for p in parts for j in p.joints), default=0)
        print('max joint index: %d' % max_joint)

    if rig_path:
        if not os.path.exists(rig_path):
            errors.append('missing rig: %s' % rig_path)
        else:
            info = read_rig(rig_path)
            print('rig: %s  bones=%d clips=%d'
                  % (os.path.basename(rig_path), info['bones'], len(info['clips'])))
            for name, dur, keys in info['clips']:
                print('  clip %-10s %.3fs keys=%d' % (name, dur, keys))
            errors.extend(info['errors'])
            if parts and all(p.skinned for p in parts):
                max_joint = max((max(j) for p in parts for j in p.joints), default=0)
                if max_joint >= info['bones']:
                    errors.append('joint index %d >= bone count %d' % (max_joint, info['bones']))

    if errors:
        print('FAIL')
        for e in errors:
            print('  - %s' % e)
        return 1
    print('OK')
    return 0


if __name__ == '__main__':
    sys.exit(main())

#!/usr/bin/env python3
"""Convert a GLB character into The Hollow Ring's text mesh format.

Output layout (all written under Models/player/):
    manifest.txt     "<roughness> <r> <g> <b> <file>" per material colour group
    player_XX.txt    VertexCount / TriangleCount / VertexList / TriangleList

The converter bakes node transforms (bind pose), rotates the model to face +Z,
scales it to a fixed height and drops it onto y = 0. Only the Python standard
library is required.
"""

import argparse
import json
import math
import os
import struct
import sys

TARGET_HEIGHT = 1.8
COMP = {5120: ('b', 1), 5121: ('B', 1), 5122: ('h', 2), 5123: ('H', 2),
        5125: ('I', 4), 5126: ('f', 4)}
NCOMP = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def load_glb(path):
    with open(path, 'rb') as f:
        data = f.read()
    magic, _version, length = struct.unpack_from('<III', data, 0)
    if magic != 0x46546C67:
        raise ValueError('not a GLB file: ' + path)
    off = 12
    gltf = None
    binary = None
    while off < length:
        clen, ctype = struct.unpack_from('<II', data, off)
        off += 8
        chunk = data[off:off + clen]
        off += clen
        if ctype == 0x4E4F534A:
            gltf = json.loads(chunk.decode('utf-8'))
        elif ctype == 0x004E4942:
            binary = chunk
    return gltf, binary


def read_accessor(g, blob, index):
    acc = g['accessors'][index]
    ncomp = NCOMP[acc['type']]
    fmt, size = COMP[acc['componentType']]
    view = g['bufferViews'][acc['bufferView']]
    base = view.get('byteOffset', 0) + acc.get('byteOffset', 0)
    stride = view.get('byteStride', ncomp * size)
    out = []
    for i in range(acc['count']):
        out.append(struct.unpack_from('<' + fmt * ncomp, blob, base + i * stride))
    return out


def node_matrix(node):
    if 'matrix' in node:
        m = node['matrix']
        # glTF stores column-major; transpose into row-major rows.
        return [[m[0], m[4], m[8], m[12]],
                [m[1], m[5], m[9], m[13]],
                [m[2], m[6], m[10], m[14]],
                [m[3], m[7], m[11], m[15]]]

    t = node.get('translation', [0.0, 0.0, 0.0])
    q = node.get('rotation', [0.0, 0.0, 0.0, 1.0])
    s = node.get('scale', [1.0, 1.0, 1.0])
    x, y, z, w = q
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
           [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
           [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]
    return [[rot[r][c] * s[c] for c in range(3)] + [t[r]] for r in range(3)] + \
           [[0.0, 0.0, 0.0, 1.0]]


def mat_mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def transform_point(m, p):
    return (m[0][0] * p[0] + m[0][1] * p[1] + m[0][2] * p[2] + m[0][3],
            m[1][0] * p[0] + m[1][1] * p[1] + m[1][2] * p[2] + m[1][3],
            m[2][0] * p[0] + m[2][1] * p[1] + m[2][2] * p[2] + m[2][3])


def transform_dir(m, d):
    return (m[0][0] * d[0] + m[0][1] * d[1] + m[0][2] * d[2],
            m[1][0] * d[0] + m[1][1] * d[1] + m[1][2] * d[2],
            m[2][0] * d[0] + m[2][1] * d[1] + m[2][2] * d[2])


def normalize(v):
    length = math.sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2])
    if length < 1e-9:
        return (0.0, 1.0, 0.0)
    return (v[0] / length, v[1] / length, v[2] / length)


def brighten(color):
    # The glTF colours are authored for a full PBR pipeline; nudge them so they
    # stay readable under the game's simple ambient + directional lighting.
    return tuple(min(1.0, (max(0.0, c) ** (1.0 / 1.6)) * 1.15) for c in color)


def gather(g, blob):
    """World-space triangles grouped by material colour."""
    nodes = g.get('nodes', [])
    parent = {}
    for i, node in enumerate(nodes):
        for child in node.get('children', []):
            parent[child] = i

    world_cache = {}

    def world_matrix(i):
        if i in world_cache:
            return world_cache[i]
        local = node_matrix(nodes[i])
        p = parent.get(i)
        result = local if p is None else mat_mul(world_matrix(p), local)
        world_cache[i] = result
        return result

    materials = g.get('materials', [])
    groups = []

    def walk(i):
        node = nodes[i]
        matrix = world_matrix(i)
        if 'mesh' in node:
            for prim in g['meshes'][node['mesh']].get('primitives', []):
                attrs = prim['attributes']
                if 'POSITION' not in attrs:
                    continue
                pos = read_accessor(g, blob, attrs['POSITION'])
                nrm = read_accessor(g, blob, attrs['NORMAL']) if 'NORMAL' in attrs else None
                idx = read_accessor(g, blob, prim['indices']) if 'indices' in prim else None
                if idx is not None:
                    flat = [v[0] for v in idx]
                else:
                    flat = list(range(len(pos)))

                mat_index = prim.get('material', 0)
                mat = materials[mat_index] if mat_index < len(materials) else {}
                pbr = mat.get('pbrMetallicRoughness', {})
                base = pbr.get('baseColorFactor', [0.7, 0.7, 0.7, 1.0])
                color = brighten(base[:3])
                roughness = float(pbr.get('roughnessFactor', 0.6))

                verts = []
                for i_v, p in enumerate(pos):
                    wp = transform_point(matrix, p)
                    n = normalize(transform_dir(matrix, nrm[i_v])) if nrm else (0.0, 1.0, 0.0)
                    verts.append((wp, n))
                tris = [(flat[k], flat[k + 1], flat[k + 2]) for k in range(0, len(flat) - 2, 3)]
                groups.append({'color': color, 'roughness': roughness,
                               'verts': verts, 'tris': tris})
        for child in node.get('children', []):
            walk(child)

    scenes = g.get('scenes')
    roots = scenes[g.get('scene', 0)]['nodes'] if scenes else range(len(nodes))
    for root in roots:
        walk(root)
    return groups


def bake_transform(groups, target_height=TARGET_HEIGHT):
    """Rotate to face +Z, scale to target_height, centre on XZ, rest on y = 0.

    target_height <= 0 keeps the authored size (props are modelled in metres).
    """
    points = [p for grp in groups for (p, _n) in grp['verts']]
    if not points:
        raise ValueError('model has no vertices')
    lo = [min(p[i] for p in points) for i in range(3)]
    hi = [max(p[i] for p in points) for i in range(3)]
    height = hi[1] - lo[1]
    if target_height > 0.0:
        scale = target_height / height if height > 1e-6 else 1.0
    else:
        scale = 1.0
    cx = (lo[0] + hi[0]) * 0.5
    cz = (lo[2] + hi[2]) * 0.5

    def xform(p):
        # glTF is right-handed with +Z forward; the game is left-handed (+Z
        # forward as well), so mirror X. That also turns glTF's CCW front faces
        # into the clockwise front faces the default D3D rasterizer expects.
        return (-(p[0] - cx) * scale, (p[1] - lo[1]) * scale, (p[2] - cz) * scale)

    for grp in groups:
        grp['verts'] = [(xform(p), (-n[0], n[1], n[2])) for (p, n) in grp['verts']]


def merge_groups(groups):
    """Merge primitives that share (nearly) the same colour."""
    merged = []
    for grp in groups:
        key = tuple(round(c * 20.0) / 20.0 for c in grp['color'])
        for out in merged:
            if out['key'] == key:
                offset = len(out['verts'])
                out['verts'] += grp['verts']
                out['tris'] += [(a + offset, b + offset, c + offset) for (a, b, c) in grp['tris']]
                break
        else:
            merged.append({'key': key, 'color': grp['color'],
                           'roughness': grp['roughness'],
                           'verts': list(grp['verts']), 'tris': list(grp['tris'])})
    # Drop tiny fragments that would just add draw calls.
    merged = [m for m in merged if len(m['tris']) >= 8]
    return merged


def write_group(path, grp):
    with open(path, 'w', encoding='utf-8') as f:
        f.write('VertexCount: %d\n' % len(grp['verts']))
        f.write('TriangleCount: %d\n' % len(grp['tris']))
        f.write('VertexList (pos, normal)\n{\n')
        for (p, n) in grp['verts']:
            f.write('\t%.6f %.6f %.6f %.6f %.6f %.6f\n' % (p[0], p[1], p[2], n[0], n[1], n[2]))
        f.write('}\nTriangleList\n{\n')
        for (a, b, c) in grp['tris']:
            f.write('\t%d %d %d\n' % (a, b, c))
        f.write('}\n')


def main():
    parser = argparse.ArgumentParser(
        description='Convert a GLB into the Hollow Ring text mesh format.')
    parser.add_argument('src', help='input .glb')
    parser.add_argument('out_dir', help='output directory')
    parser.add_argument('--height', type=float, default=TARGET_HEIGHT,
                        help='target height in metres; 0 keeps the authored size')
    parser.add_argument('--prefix', default='player',
                        help='output file prefix (default: player)')
    args = parser.parse_args()

    src, out_dir = args.src, args.out_dir
    g, blob = load_glb(src)
    groups = merge_groups(gather(g, blob))
    bake_transform(groups, args.height)
    os.makedirs(out_dir, exist_ok=True)

    for old in os.listdir(out_dir):
        if old.startswith(args.prefix + '_') and old.endswith('.txt'):
            os.remove(os.path.join(out_dir, old))

    manifest = []
    for i, grp in enumerate(groups):
        name = '%s_%02d.txt' % (args.prefix, i)
        write_group(os.path.join(out_dir, name), grp)
        r, gg, b = grp['color']
        manifest.append('%s %.3f %.3f %.3f %s' % (name, r, gg, b, grp['roughness']))

    with open(os.path.join(out_dir, 'manifest.txt'), 'w', encoding='utf-8') as f:
        f.write('# file diffuseR diffuseG diffuseB roughness\n')
        f.write('\n'.join(manifest))
        f.write('\n')

    print('%d groups' % len(groups))
    for line in manifest:
        print('  ' + line)
    return 0


if __name__ == '__main__':
    sys.exit(main())

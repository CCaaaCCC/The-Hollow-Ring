#!/usr/bin/env python3
"""Convert a GLB character into The Hollow Ring's text mesh format.

Static assets (no glTF skin) keep the original layout:
    manifest.txt            "<file> <r> <g> <b> <roughness>" per colour group
    <prefix>_XX.txt         VertexCount / TriangleCount / VertexList / TriangleList

Skinned assets additionally carry per-vertex weights/joints and emit a rig file:
    <prefix>_rig.txt        bones, inverse bind matrices and animation clips

The converter bakes node transforms (bind pose), rotates the model to face +Z,
scales it to a fixed height and drops it onto y = 0.  The same bake matrix is
applied to the skeleton, so the runtime can render in-game coordinates.  Only
the Python standard library is required.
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

CLIP_NAMES = ('Idle', 'Walk', 'Run', 'Attack', 'Cast', 'Hit')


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
        # glTF stores a column-major column-vector matrix. The converter works
        # with row-vector matrices (p' = p * M), which is its transpose: simply
        # reshape the column-major data into rows.
        return [[m[0], m[1], m[2], m[3]],
                [m[4], m[5], m[6], m[7]],
                [m[8], m[9], m[10], m[11]],
                [m[12], m[13], m[14], m[15]]]

    t = node.get('translation', [0.0, 0.0, 0.0])
    q = node.get('rotation', [0.0, 0.0, 0.0, 1.0])
    s = node.get('scale', [1.0, 1.0, 1.0])
    x, y, z, w = q
    # Row-vector rotation (transpose of the glTF column-vector matrix).
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w)],
           [2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w)],
           [2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y)]]
    rows = [[rot[r][c] * s[r] for c in range(3)] + [0.0] for r in range(3)]
    rows.append([t[0], t[1], t[2], 1.0])
    return rows


def mat_identity():
    return [[1.0 if r == c else 0.0 for c in range(4)] for r in range(4)]


def mat_mul(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(4)) for c in range(4)] for r in range(4)]


def mat_inverse(m):
    a = [list(map(float, row)) + [1.0 if r == c else 0.0 for c in range(4)]
         for r, row in enumerate(m)]
    for col in range(4):
        pivot = max(range(col, 4), key=lambda r: abs(a[r][col]))
        if abs(a[pivot][col]) < 1e-12:
            raise ValueError('singular matrix')
        if pivot != col:
            a[col], a[pivot] = a[pivot], a[col]
        pv = a[col][col]
        a[col] = [v / pv for v in a[col]]
        for r in range(4):
            if r == col:
                continue
            f = a[r][col]
            if abs(f) < 1e-15:
                continue
            a[r] = [a[r][c] - f * a[col][c] for c in range(8)]
    return [row[4:] for row in a]


def quat_from_matrix(m):
    # m is a row-major row-vector rotation; transpose into column-vector
    # convention before running the standard Shepperd extraction.
    c00, c01, c02 = m[0][0], m[1][0], m[2][0]
    c10, c11, c12 = m[0][1], m[1][1], m[2][1]
    c20, c21, c22 = m[0][2], m[1][2], m[2][2]
    tr = c00 + c11 + c22
    if tr > 0.0:
        s = math.sqrt(tr + 1.0) * 2.0
        w = 0.25 * s
        x = (c21 - c12) / s
        y = (c02 - c20) / s
        z = (c10 - c01) / s
    elif c00 > c11 and c00 > c22:
        s = math.sqrt(1.0 + c00 - c11 - c22) * 2.0
        w = (c21 - c12) / s
        x = 0.25 * s
        y = (c01 + c10) / s
        z = (c02 + c20) / s
    elif c11 > c22:
        s = math.sqrt(1.0 + c11 - c00 - c22) * 2.0
        w = (c02 - c20) / s
        x = (c01 + c10) / s
        y = 0.25 * s
        z = (c12 + c21) / s
    else:
        s = math.sqrt(1.0 + c22 - c00 - c11) * 2.0
        w = (c10 - c01) / s
        x = (c02 + c20) / s
        y = (c12 + c21) / s
        z = 0.25 * s
    length = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    return (x / length, y / length, z / length, w / length)


def mat_decompose(m):
    t = (m[3][0], m[3][1], m[3][2])
    rows = [m[0][:3], m[1][:3], m[2][:3]]
    sx = math.sqrt(sum(v * v for v in rows[0])) or 1.0
    sy = math.sqrt(sum(v * v for v in rows[1])) or 1.0
    sz = math.sqrt(sum(v * v for v in rows[2])) or 1.0
    det = (rows[0][0] * (rows[1][1] * rows[2][2] - rows[1][2] * rows[2][1])
           - rows[0][1] * (rows[1][0] * rows[2][2] - rows[1][2] * rows[2][0])
           + rows[0][2] * (rows[1][0] * rows[2][1] - rows[1][1] * rows[2][0]))
    if det < 0.0:
        sx = -sx
    scale = (sx, sy, sz)
    rot = [[rows[r][c] / scale[r] for c in range(3)] for r in range(3)]
    return t, scale, quat_from_matrix(rot)


def quat_slerp(a, b, t):
    dot = sum(x * y for x, y in zip(a, b))
    if dot < 0.0:
        b = tuple(-v for v in b)
        dot = -dot
    if dot > 0.9995:
        out = [a[i] + (b[i] - a[i]) * t for i in range(4)]
        length = math.sqrt(sum(v * v for v in out)) or 1.0
        return tuple(v / length for v in out)
    theta0 = math.acos(max(-1.0, min(1.0, dot)))
    sin0 = math.sin(theta0)
    if abs(sin0) < 1e-9:
        return a
    theta = theta0 * t
    s0 = math.sin(theta0 - theta) / sin0
    s1 = math.sin(theta) / sin0
    return tuple(a[i] * s0 + b[i] * s1 for i in range(4))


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


def node_parent_map(nodes):
    parent = {}
    for i, node in enumerate(nodes):
        for child in node.get('children', []):
            parent[child] = i
    return parent


def gather(g, blob, bone_maps=None):
    """World-space triangles grouped by material colour.

    When bone_maps is not None, JOINTS_0/WEIGHTS_0 are remapped into the global
    bone table and stored per vertex.
    """
    nodes = g.get('nodes', [])
    parent = node_parent_map(nodes)
    world_cache = {}

    def world_matrix(i):
        if i in world_cache:
            return world_cache[i]
        local = node_matrix(nodes[i])
        p = parent.get(i)
        result = local if p is None else mat_mul(local, world_matrix(p))
        world_cache[i] = result
        return result

    materials = g.get('materials', [])
    groups = []

    def walk(i):
        node = nodes[i]
        matrix = world_matrix(i)
        if 'mesh' in node:
            skin_index = node.get('skin')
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

                joints = None
                weights = None
                if (bone_maps is not None and skin_index is not None
                        and 'JOINTS_0' in attrs and 'WEIGHTS_0' in attrs):
                    raw_joints = read_accessor(g, blob, attrs['JOINTS_0'])
                    raw_weights = read_accessor(g, blob, attrs['WEIGHTS_0'])
                    remap = bone_maps[skin_index]
                    joints = []
                    weights = []
                    for jv, wv in zip(raw_joints, raw_weights):
                        joints.append(tuple(remap[int(v)] for v in jv))
                        weights.append(tuple(float(v) for v in wv))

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
                               'verts': verts, 'tris': tris,
                               'joints': joints, 'weights': weights})
        for child in node.get('children', []):
            walk(child)

    scenes = g.get('scenes')
    roots = scenes[g.get('scene', 0)]['nodes'] if scenes else range(len(nodes))
    for root in roots:
        walk(root)
    return groups


def bake_matrix(groups, target_height=TARGET_HEIGHT):
    """Build the row-vector bake matrix B used for both mesh and skeleton."""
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
    # Mirrors X (right-handed glTF -> left-handed game), scales and drops the
    # model onto y = 0, matching the previous static converter.
    return [[-scale, 0.0, 0.0, 0.0],
            [0.0, scale, 0.0, 0.0],
            [0.0, 0.0, scale, 0.0],
            [cx * scale, -lo[1] * scale, -cz * scale, 1.0]]


def apply_bake(groups, B):
    # B mirrors X (right-handed glTF -> left-handed game); flip the triangle
    # winding so faces stay outward-facing under D3D12_CULL_MODE_BACK.
    flip = (B[0][0] * (B[1][1] * B[2][2] - B[1][2] * B[2][1])
            - B[0][1] * (B[1][0] * B[2][2] - B[1][2] * B[2][0])
            + B[0][2] * (B[1][0] * B[2][1] - B[1][1] * B[2][0])) < 0.0
    for grp in groups:
        grp['verts'] = [(transform_point(B, p), normalize((-n[0], n[1], n[2])))
                        for (p, n) in grp['verts']]
        if flip:
            grp['tris'] = [(a, c, b) for (a, b, c) in grp['tris']]


def merge_groups(groups):
    """Merge primitives that share (nearly) the same colour."""
    merged = []
    for grp in groups:
        key = tuple(round(c * 20.0) / 20.0 for c in grp['color'])
        for out in merged:
            if out['key'] == key:
                offset = len(out['verts'])
                out['verts'] += grp['verts']
                out['tris'] += [(a + offset, b + offset, c + offset)
                                for (a, b, c) in grp['tris']]
                if grp.get('joints') is not None and out.get('joints') is not None:
                    out['joints'] += grp['joints']
                    out['weights'] += grp['weights']
                break
        else:
            merged.append({'key': key, 'color': grp['color'],
                           'roughness': grp['roughness'],
                           'verts': list(grp['verts']), 'tris': list(grp['tris']),
                           'joints': list(grp['joints']) if grp.get('joints') is not None else None,
                           'weights': list(grp['weights']) if grp.get('weights') is not None else None})
    # Drop tiny fragments that would just add draw calls.
    merged = [m for m in merged if len(m['tris']) >= 8]
    return merged


def pack_influences(weights, joints):
    """Top-three influences normalized for the runtime's 3-weight shader."""
    pairs = sorted(zip(weights, joints), key=lambda item: -item[0])[:3]
    total = sum(p[0] for p in pairs)
    if total <= 1e-9:
        return (1.0, 0.0, 0.0, 0.0), (0, 0, 0, 0)
    out_w = [p[0] / total for p in pairs] + [0.0]
    out_j = [int(p[1]) for p in pairs] + [0]
    while len(out_w) < 4:
        out_w.append(0.0)
        out_j.append(0)
    return tuple(out_w), tuple(out_j)


def write_group(path, grp, skinned):
    with open(path, 'w', encoding='utf-8') as f:
        f.write('VertexCount: %d\n' % len(grp['verts']))
        f.write('TriangleCount: %d\n' % len(grp['tris']))
        if skinned:
            f.write('SkinCount: 4\n')
            f.write('VertexList (pos, normal, weights, joints)\n{\n')
            for i, (p, n) in enumerate(grp['verts']):
                w, j = pack_influences(grp['weights'][i], grp['joints'][i])
                f.write('\t%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %d %d %d %d\n'
                        % (p[0], p[1], p[2], n[0], n[1], n[2],
                           w[0], w[1], w[2], w[3], j[0], j[1], j[2], j[3]))
        else:
            f.write('VertexList (pos, normal)\n{\n')
            for (p, n) in grp['verts']:
                f.write('\t%.6f %.6f %.6f %.6f %.6f %.6f\n'
                        % (p[0], p[1], p[2], n[0], n[1], n[2]))
        f.write('}\nTriangleList\n{\n')
        for (a, b, c) in grp['tris']:
            f.write('\t%d %d %d\n' % (a, b, c))
        f.write('}\n')


def build_skeleton(g):
    """Return (bones, node_to_bone, skin_maps, top_nodes).

    bones[0] is the synthetic root that carries the bake matrix; bones[1:]
    follow the glTF skin joints in parent-before-child order.
    """
    nodes = g.get('nodes', [])
    parent = node_parent_map(nodes)
    skins = g.get('skins', [])

    top_nodes = []
    skin_joint_nodes = []
    joint_nodes = []
    for skin in skins:
        joints = list(skin.get('joints', []))
        skin_joint_nodes.append(joints)
        for node in joints:
            if node not in joint_nodes:
                joint_nodes.append(node)

    joint_set = set(joint_nodes)

    def joint_parent(node):
        p = parent.get(node)
        while p is not None and p not in joint_set:
            p = parent.get(p)
        return p

    children = {node: [] for node in joint_nodes}
    roots = []
    for node in joint_nodes:
        p = joint_parent(node)
        if p is None:
            roots.append(node)
        else:
            children[p].append(node)

    order = []
    seen = set()

    def visit(node):
        if node in seen:
            return
        seen.add(node)
        order.append(node)
        for child in children[node]:
            visit(child)

    for node in roots:
        visit(node)
    for node in joint_nodes:
        if node not in seen:
            visit(node)

    node_to_bone = {node: 1 + i for i, node in enumerate(order)}
    bones = [{'node': None, 'parent': -1}]
    for node in order:
        p = joint_parent(node)
        bones.append({'node': node,
                      'parent': 0 if p is None else node_to_bone[p]})

    skin_maps = [[node_to_bone[node] for node in joints]
                 for joints in skin_joint_nodes]
    return bones, node_to_bone, skin_maps, roots


def node_world_function(g):
    nodes = g.get('nodes', [])
    parent = node_parent_map(nodes)
    cache = {}

    def world(i):
        if i in cache:
            return cache[i]
        local = node_matrix(nodes[i])
        p = parent.get(i)
        result = local if p is None else mat_mul(local, world(p))
        cache[i] = result
        return result

    return world


def sample_sequence(times, values, t, is_quat=False):
    if not times:
        return None
    if len(times) == 1:
        return values[0]
    if t <= times[0]:
        return values[0]
    if t >= times[-1]:
        return values[-1]
    for i in range(len(times) - 1):
        if times[i] <= t <= times[i + 1]:
            span = times[i + 1] - times[i]
            alpha = 0.0 if span <= 1e-9 else (t - times[i]) / span
            if is_quat:
                return quat_slerp(values[i], values[i + 1], alpha)
            return tuple(values[i][k] + (values[i + 1][k] - values[i][k]) * alpha
                         for k in range(len(values[i])))
    return values[-1]


def build_animations(g, blob, node_to_bone, bone_count, bind_trs, root_trs):
    """"""
    animations = {}

    for anim in g.get('animations', []):
        name = anim.get('name', 'Animation')
        clean = name.split('|')[-1]
        for known in CLIP_NAMES:
            if known.lower() in clean.lower():
                clean = known
                break

        channels = {}
        duration = 0.0
        for channel in anim.get('channels', []):
            target = channel.get('target', {})
            node = target.get('node')
            path = target.get('path')
            if node is None or path not in ('translation', 'rotation', 'scale'):
                continue
            sampler = anim['samplers'][channel['sampler']]
            times = [v[0] for v in read_accessor(g, blob, sampler['input'])]
            values = read_accessor(g, blob, sampler['output'])
            if sampler.get('interpolation', 'LINEAR') == 'CUBICSPLINE':
                values = [values[i * 3 + 1] for i in range(len(times))]
            if path == 'rotation':
                values = [tuple(v) for v in values]
            else:
                values = [tuple(v) for v in values]
            if times:
                duration = max(duration, times[-1])
            if node in node_to_bone:
                channels[(node_to_bone[node], path)] = (times, values)

        duration = max(duration, 1.0 / 30.0)
        root_t, root_s, root_q = root_trs
        root_key = (root_t[0], root_t[1], root_t[2],
                    root_s[0], root_s[1], root_s[2],
                    root_q[0], root_q[1], root_q[2], root_q[3])
        bones = []
        for bone_index in range(bone_count):
            if bone_index == 0:
                keys = [(0.0,) + root_key, (duration,) + root_key]
                bones.append(keys)
                continue

            default_t, default_s, default_q = bind_trs[bone_index]
            times = {0.0, duration}
            for path in ('translation', 'rotation', 'scale'):
                entry = channels.get((bone_index, path))
                if entry is not None:
                    times.update(entry[0])
            key_times = sorted(times)
            keys = []
            for t in key_times:
                tr = channels.get((bone_index, 'translation'))
                rot = channels.get((bone_index, 'rotation'))
                sc = channels.get((bone_index, 'scale'))
                trans = sample_sequence(tr[0], tr[1], t) if tr else default_t
                quat = sample_sequence(rot[0], rot[1], t, True) if rot else default_q
                scale = sample_sequence(sc[0], sc[1], t) if sc else default_s
                keys.append((t,
                             trans[0], trans[1], trans[2],
                             scale[0], scale[1], scale[2],
                             quat[0], quat[1], quat[2], quat[3]))
            if len(keys) < 2:
                keys = [keys[0], keys[0]]
            bones.append(keys)

        animations[clean] = (duration, bones)

    ordered = []
    for name in CLIP_NAMES:
        if name in animations:
            ordered.append((name, animations[name]))
    for name, data in animations.items():
        if name not in CLIP_NAMES:
            ordered.append((name, data))
    return ordered


def write_rig(path, bones, inverse_binds, clips):
    with open(path, 'w', encoding='utf-8') as f:
        f.write('BoneCount: %d\n' % len(bones))
        f.write('Bones\n{\n')
        for i, bone in enumerate(bones):
            inv = inverse_binds[i]
            values = ' '.join('%.6f' % v for row in inv for v in row)
            f.write('\t%d %d %s\n' % (i, bone['parent'], values))
        f.write('}\n')
        f.write('ClipCount: %d\n' % len(clips))
        for name, (duration, bone_keys) in clips:
            f.write('Clip %s\n{\n' % name)
            for i, keys in enumerate(bone_keys):
                f.write('\tBone %d Keys: %d\n\t{\n' % (i, len(keys)))
                for key in keys:
                    f.write('\t\t%.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f %.6f\n'
                            % key)
                f.write('\t}\n')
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
    skinned = bool(g.get('skins'))

    bones = None
    node_to_bone = {}
    skin_maps = None
    top_nodes = []
    if skinned:
        bones, node_to_bone, skin_maps, top_nodes = build_skeleton(g)
        groups = merge_groups(gather(g, blob, bone_maps=skin_maps))
    else:
        groups = merge_groups(gather(g, blob))

    B = bake_matrix(groups, args.height)
    apply_bake(groups, B)
    os.makedirs(out_dir, exist_ok=True)

    for old in os.listdir(out_dir):
        if old.startswith(args.prefix + '_') and old.endswith('.txt'):
            os.remove(os.path.join(out_dir, old))

    manifest = []
    for i, grp in enumerate(groups):
        name = '%s_%02d.txt' % (args.prefix, i)
        write_group(os.path.join(out_dir, name), grp, skinned)
        r, gg, b = grp['color']
        manifest.append('%s %.3f %.3f %.3f %s' % (name, r, gg, b, grp['roughness']))

    with open(os.path.join(out_dir, 'manifest.txt'), 'w', encoding='utf-8') as f:
        f.write('# file diffuseR diffuseG diffuseB roughness\n')
        f.write('\n'.join(manifest))
        f.write('\n')

    print('%d groups' % len(groups))
    for line in manifest:
        print('  ' + line)

    if skinned:
        nodes = g.get('nodes', [])
        parent = node_parent_map(nodes)
        world = node_world_function(g)

        root_parent_world = mat_identity()
        if top_nodes:
            p = parent.get(top_nodes[0])
            if p is not None:
                root_parent_world = world(p)
        root_local = mat_mul(root_parent_world, B)

        inverse_binds = [mat_inverse(root_local)]
        bind_trs = [mat_decompose(root_local)]
        for bone in bones[1:]:
            node = bone['node']
            game_world = mat_mul(world(node), B)
            inverse_binds.append(mat_inverse(game_world))
            bind_trs.append(mat_decompose(node_matrix(nodes[node])))

        clips = build_animations(g, blob, node_to_bone, len(bones), bind_trs,
                                 mat_decompose(root_local))
        rig_path = os.path.join(out_dir, args.prefix + '_rig.txt')
        write_rig(rig_path, bones, inverse_binds, clips)

        print('rig: %d bones, %d clips -> %s' % (len(bones), len(clips), rig_path))
        for name, (duration, keys) in clips:
            total_keys = sum(len(k) for k in keys)
            print('  clip %-8s %.3fs  bones=%d keys=%d'
                  % (name, duration, len(keys), total_keys))

    return 0


if __name__ == '__main__':
    sys.exit(main())

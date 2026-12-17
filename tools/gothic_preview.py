#!/usr/bin/env python3
"""Software preview renderer for The Hollow Ring text models.

No GPU, no Blender, no window: a small numpy z-buffer rasteriser that renders
any text model (static or skinned, single file or manifest) into a PNG contact
sheet so silhouettes, colour groups, orientation and animation poses can be
checked headlessly.

    python tools/gothic_preview.py Models/skull/skull_00.txt --views front,side,top,iso
    python tools/gothic_preview.py Models/player_skinned --views front,iso \
        --clip Attack --times 0,0.1,0.2,0.3
    python tools/gothic_preview.py Models/props/ritual_pylon --views iso

Views are named by where the camera sits relative to the model:
    front  camera on +Z (shows the +Z side of the model)
    back   camera on -Z
    right  camera on +X
    left   camera on -X
    top    camera on +Y
    iso    camera on (+X, +Y, +Z)   iso_back is the mirrored three-quarter view
"""

import argparse
import math
import os
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from model_stats import Part, load_manifest, read_rig  # noqa: E402

VIEWS = {
    'front': (0.0, 0.0, 1.0),
    'back': (0.0, 0.0, -1.0),
    'right': (1.0, 0.0, 0.0),
    'left': (-1.0, 0.0, 0.0),
    'top': (0.0, 1.0, 0.0),
    'iso': (0.72, 0.48, 0.85),
    'iso_back': (-0.72, 0.48, -0.85),
}


# --------------------------------------------------------------------------
# skinning (mirrors Common/SkinnedData.cpp + Shaders/Common.hlsl)
# --------------------------------------------------------------------------

def quat_to_row_matrix(q):
    """Quaternion (x, y, z, w) -> rotation matrix for row-vector maths."""
    x, y, z, w = q
    n = math.sqrt(x * x + y * y + z * z + w * w)
    if n < 1e-9:
        return np.eye(3)
    x, y, z, w = x / n, y / n, z / n, w / n
    rc = np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    return rc.T


def affine_row(scale, quat, trans):
    m = np.eye(4)
    m[:3, :3] = np.diag(scale) @ quat_to_row_matrix(quat)
    m[3, :3] = trans
    return m


def slerp(a, b, t):
    dot = float(np.dot(a, b))
    if dot < 0.0:
        b = -b
        dot = -dot
    if dot > 0.9995:
        out = a + (b - a) * t
        return out / (np.linalg.norm(out) or 1.0)
    theta0 = math.acos(max(-1.0, min(1.0, dot)))
    sin0 = math.sin(theta0)
    if abs(sin0) < 1e-9:
        return a
    s0 = math.sin(theta0 - theta0 * t) / sin0
    s1 = math.sin(theta0 * t) / sin0
    return a * s0 + b * s1


class Rig(object):
    def __init__(self, path):
        tokens = open(path, 'r', encoding='utf-8').read().split()
        self.parents = []
        self.offsets = []
        self.clips = {}
        i = 0
        assert tokens[i] == 'BoneCount:'
        n = int(tokens[i + 1]); i += 2
        assert tokens[i] == 'Bones' and tokens[i + 1] == '{'
        i += 2
        for b in range(n):
            self.parents.append(int(tokens[i + 1]))
            self.offsets.append(np.array([float(v) for v in tokens[i + 2:i + 18]]).reshape(4, 4))
            i += 18
        assert tokens[i] == '}'
        i += 1
        assert tokens[i] == 'ClipCount:'
        clips = int(tokens[i + 1]); i += 2
        for _ in range(clips):
            assert tokens[i] == 'Clip'
            name = tokens[i + 1]
            assert tokens[i + 2] == '{'
            i += 3
            bones = []
            for b in range(n):
                assert tokens[i] == 'Bone' and int(tokens[i + 1]) == b
                kcount = int(tokens[i + 3])
                i += 5
                keys = []
                for k in range(kcount):
                    vals = [float(v) for v in tokens[i + k * 11:i + (k + 1) * 11]]
                    keys.append(vals)
                i += kcount * 11
                assert tokens[i] == '}'
                i += 1
                bones.append(np.array(keys))
            assert tokens[i] == '}'
            i += 1
            self.clips[name] = bones
        self.count = n

    def duration(self, clip):
        return float(max(keys[-1][0] for keys in self.clips[clip]))

    def final_transforms(self, clip, t):
        keys = self.clips[clip]
        local = []
        for bone_keys in keys:
            if t <= bone_keys[0][0]:
                k = bone_keys[0]
            elif t >= bone_keys[-1][0]:
                k = bone_keys[-1]
            else:
                j = 0
                while not (bone_keys[j][0] <= t <= bone_keys[j + 1][0]):
                    j += 1
                a, b = bone_keys[j], bone_keys[j + 1]
                span = b[0] - a[0]
                alpha = 0.0 if span <= 1e-9 else (t - a[0]) / span
                k = a.copy()
                k[0] = t
                k[1:4] = a[1:4] + (b[1:4] - a[1:4]) * alpha
                k[4:7] = a[4:7] + (b[4:7] - a[4:7]) * alpha
                k[7:11] = slerp(a[7:11], b[7:11], alpha)
            local.append(affine_row(k[4:7], k[7:11], k[1:4]))
        to_root = [None] * self.count
        to_root[0] = local[0]
        for i in range(1, self.count):
            p = self.parents[i]
            to_root[i] = local[i] @ to_root[p] if 0 <= p < i else local[i]
        return [self.offsets[i] @ to_root[i] for i in range(self.count)]


def skin_positions(verts, weights, joints, finals):
    out = np.zeros_like(verts)
    hom = np.concatenate([verts, np.ones((len(verts), 1))], axis=1)
    for slot in range(4):
        w = weights[:, slot:slot + 1]
        idx = joints[:, slot]
        mats = np.stack([finals[int(j)] for j in idx])
        out += w * np.einsum('vi,vij->vj', hom, mats)[:, :3]
    return out


def skin_normals(normals, weights, joints, finals):
    out = np.zeros_like(normals)
    for slot in range(4):
        w = weights[:, slot:slot + 1]
        idx = joints[:, slot]
        mats = np.stack([finals[int(j)][:3, :3] for j in idx])
        out += w * np.einsum('vi,vij->vj', normals, mats)
    return out


# --------------------------------------------------------------------------
# rasteriser
# --------------------------------------------------------------------------

def camera_basis(dir_to_cam):
    d = np.array(dir_to_cam, dtype=float)
    d /= np.linalg.norm(d)
    up = np.array([0.0, 1.0, 0.0])
    if abs(d[1]) > 0.95:
        up = np.array([0.0, 0.0, 1.0])
    right = np.cross(up, d)
    right /= np.linalg.norm(right)
    true_up = np.cross(d, right)
    return right, true_up, d


def render(tris_pos, colors, emissive, view, size=512, margin=0.08,
           light=(0.55, 0.75, 0.55), ambient=0.30, background=(0.07, 0.08, 0.10),
           tri_normals=None, cull=False):
    """tris_pos: (T, 3, 3) world triangles; colors: (T, 3) linear rgb.

    The key light is expressed in camera space (right, up, to-camera) so the
    side facing the viewer is always lit, exactly like the in-game camera.
    Shading interpolates the vertex normals per pixel, matching BasicLit.
    """
    right, up, fwd = camera_basis(VIEWS[view] if isinstance(view, str) else view)
    pts = tris_pos.reshape(-1, 3)
    x = pts @ right
    y = pts @ up
    z = pts @ fwd                       # larger = closer to camera
    cx, cy = (x.min() + x.max()) * 0.5, (y.min() + y.max()) * 0.5
    span = max(x.max() - x.min(), y.max() - y.min()) * (1.0 + 2.0 * margin)
    if span < 1e-6:
        span = 1.0
    scale = size / span

    px = (x - cx) * scale + size * 0.5
    py = size * 0.5 - (y - cy) * scale

    img = np.zeros((size, size, 3), dtype=np.float64)
    img[:] = background
    zbuf = np.full((size, size), -1e18, dtype=np.float64)

    tri_x = px.reshape(-1, 3)
    tri_y = py.reshape(-1, 3)
    tri_z = z.reshape(-1, 3)

    # face normals in world space (fallback when no vertex normals are given)
    e1 = tris_pos[:, 1] - tris_pos[:, 0]
    e2 = tris_pos[:, 2] - tris_pos[:, 0]
    nrm = np.cross(e1, e2)
    ln = np.linalg.norm(nrm, axis=1)
    valid = ln > 1e-12
    nrm[valid] /= ln[valid][:, None]
    if tri_normals is None:
        tri_normals = np.repeat(nrm[:, None, :], 3, axis=1)
    facing = nrm @ fwd
    nrm[facing < 0] *= -1.0

    l = np.array(light, dtype=float)
    l /= np.linalg.norm(l)
    world_light = right * l[0] + up * l[1] + fwd * l[2]

    for t in range(len(tris_pos)):
        if not valid[t]:
            continue
        if cull and facing[t] < 0.0:
            continue
        x0, x1, x2 = tri_x[t]
        y0, y1, y2 = tri_y[t]
        minx = max(int(math.floor(min(x0, x1, x2))), 0)
        maxx = min(int(math.ceil(max(x0, x1, x2))), size - 1)
        miny = max(int(math.floor(min(y0, y1, y2))), 0)
        maxy = min(int(math.ceil(max(y0, y1, y2))), size - 1)
        if minx > maxx or miny > maxy:
            continue
        xs = np.arange(minx, maxx + 1) + 0.5
        ys = np.arange(miny, maxy + 1) + 0.5
        gx, gy = np.meshgrid(xs, ys)
        den = (y1 - y2) * (x0 - x2) + (x2 - x1) * (y0 - y2)
        if abs(den) < 1e-9:
            continue
        w0 = ((y1 - y2) * (gx - x2) + (x2 - x1) * (gy - y2)) / den
        w1 = ((y2 - y0) * (gx - x2) + (x0 - x2) * (gy - y2)) / den
        w2 = 1.0 - w0 - w1
        inside = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
        if not inside.any():
            continue
        depth = w0 * tri_z[t][0] + w1 * tri_z[t][1] + w2 * tri_z[t][2]
        sub = zbuf[miny:maxy + 1, minx:maxx + 1]
        hit = inside & (depth > sub)
        if not hit.any():
            continue
        sub[hit] = depth[hit]
        n = (w0[..., None] * tri_normals[t, 0] + w1[..., None] * tri_normals[t, 1]
             + w2[..., None] * tri_normals[t, 2])
        n = n / np.maximum(np.linalg.norm(n, axis=-1, keepdims=True), 1e-9)
        facing_px = n @ fwd
        n = np.where(facing_px[..., None] < 0.0, -n, n)
        lam = np.clip(n @ world_light, 0.0, 1.0)
        rim = np.clip(1.0 - np.abs(facing_px), 0.0, 1.0) ** 3
        shade = ambient + 0.78 * lam + 0.10 * rim
        if emissive is not None and emissive[t]:
            px = np.broadcast_to(colors[t] * 1.6, shade.shape + (3,))
        else:
            px = colors[t] * shade[..., None]
        region = img[miny:maxy + 1, minx:maxx + 1]
        region[hit] = px[hit]

    return np.clip(img, 0.0, 1.0)


def to_srgb(linear):
    return np.clip(np.where(linear <= 0.0031308, linear * 12.92,
                            1.055 * np.power(np.maximum(linear, 1e-9), 1 / 2.4) - 0.055),
                   0.0, 1.0)


# --------------------------------------------------------------------------
# model loading
# --------------------------------------------------------------------------

class Model(object):
    def __init__(self):
        self.parts = []          # (Part, rgb, emissive)

    @staticmethod
    def load(path, emissive_meta=True):
        model = Model()
        if os.path.isdir(path):
            manifest = os.path.join(path, 'manifest.txt')
        else:
            manifest = path
        if os.path.basename(manifest) == 'manifest.txt':
            for f, rgb, _rough, meta in load_manifest(manifest):
                part = Part(f).load()
                emissive = emissive_meta and float(meta.get('emissive', 0.0)) > 0.0
                model.parts.append((part, rgb, emissive))
        else:
            part = Part(path).load()
            model.parts.append((part, (0.55, 0.52, 0.42), False))
        return model

    def triangles(self, rig=None, clip=None, time=0.0):
        pos, col, emi, nrm = [], [], [], []
        for part, rgb, emissive in self.parts:
            verts = np.array(part.verts, dtype=float).reshape(-1, 3)
            normals = np.array(part.normals, dtype=float).reshape(-1, 3)
            if rig is not None and part.skinned and clip is not None:
                weights = np.zeros((len(verts), 4))
                weights[:, :3] = np.array(part.weights, dtype=float)
                weights[:, 3] = 1.0 - weights[:, :3].sum(axis=1)
                joints = np.array(part.joints, dtype=int)
                finals = rig.final_transforms(clip, time)
                verts = skin_positions(verts, weights, joints, finals)
                normals = skin_normals(normals, weights, joints, finals)
            tris = np.array(part.tris, dtype=int)
            pos.append(verts[tris])
            nrm.append(normals[tris])
            col.append(np.tile(np.array(rgb, dtype=float), (len(tris), 1)))
            emi.append(np.full(len(tris), emissive))
        return (np.concatenate(pos), np.concatenate(col), np.concatenate(emi),
                np.concatenate(nrm))


def contact_sheet(images, labels=None, pad=6):
    h = images[0].shape[0]
    w = images[0].shape[1]
    cols = min(len(images), 4)
    rows = (len(images) + cols - 1) // cols
    sheet = np.zeros((rows * h + (rows + 1) * pad, cols * w + (cols + 1) * pad, 3))
    sheet[:] = (0.03, 0.035, 0.045)
    for i, im in enumerate(images):
        r, c = divmod(i, cols)
        y0 = pad + r * (h + pad)
        x0 = pad + c * (w + pad)
        sheet[y0:y0 + h, x0:x0 + w] = im
    out = Image.fromarray((to_srgb(sheet) * 255).astype(np.uint8))
    if labels:
        from PIL import ImageDraw
        draw = ImageDraw.Draw(out)
        for i, text in enumerate(labels):
            r, c = divmod(i, cols)
            draw.text((pad + c * (w + pad) + 6, pad + r * (h + pad) + 4), text, fill=(190, 200, 215))
    return out


def find_rig(directory):
    """Any *_rig.txt next to the manifest (the directory name need not match)."""
    for name in sorted(os.listdir(directory)):
        if name.endswith('_rig.txt'):
            return os.path.join(directory, name)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('path')
    ap.add_argument('--out', default=None)
    ap.add_argument('--views', default='front,right,top,iso')
    ap.add_argument('--size', type=int, default=512)
    ap.add_argument('--rig', default=None)
    ap.add_argument('--clip', default=None)
    ap.add_argument('--times', default=None, help='comma separated clip times -> pose row')
    ap.add_argument('--cull', action='store_true',
                    help='apply back-face culling exactly like the game rasteriser')
    args = ap.parse_args()

    model = Model.load(args.path)
    rig = None
    rig_path = args.rig
    if rig_path is None and os.path.isdir(args.path):
        rig_path = find_rig(args.path)
    if rig_path:
        rig = Rig(rig_path)

    views = [v.strip() for v in args.views.split(',') if v.strip()]
    images, labels = [], []

    if args.clip and args.times and rig is not None:
        for t in [float(x) for x in args.times.split(',')]:
            for view in views:
                pos, col, emi, nrm = model.triangles(rig, args.clip, t)
                images.append(render(pos, col, emi, view, args.size, tri_normals=nrm,
                                     cull=args.cull))
                labels.append('%s t=%.2f %s' % (args.clip, t, view))
    else:
        pos, col, emi, nrm = model.triangles(rig, args.clip, 0.0)
        for view in views:
            images.append(render(pos, col, emi, view, args.size, tri_normals=nrm,
                                 cull=args.cull))
            labels.append(view)

    out = args.out
    if out is None:
        name = os.path.basename(os.path.abspath(args.path)).replace('.txt', '')
        out = os.path.join('.screenshots', 'preview_%s.png' % name)
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    contact_sheet(images, labels).save(out)
    print('wrote %s (%d views, %d triangles)'
          % (out, len(images), sum(len(p[0].tris) for p in model.parts)))


if __name__ == '__main__':
    main()

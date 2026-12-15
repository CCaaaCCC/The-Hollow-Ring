"""Procedural Blender asset factory for The Hollow Ring.

Every model is generated from primitives so the project owns all of its art
(no external downloads, no licence bookkeeping). Run headless:

    blender.exe --background --factory-startup --python tools/blender_assets.py -- \
        --out Models/src/blender --preview .screenshots [--asset name]

The script builds in "game space" (X right, Y up, Z forward), rotates the
result into Blender's Z-up space, exports GLB (which lands facing +Z after the
Y-up conversion) and renders a Workbench preview PNG per asset. The GLB is then
converted by tools/glb_to_model.py into the project's text mesh format.
"""

import argparse
import math
import os
import random
import sys

import bpy
from mathutils import Euler, Matrix, Vector

PI = math.pi


# --------------------------------------------------------------------------
# Palette: values are the FINAL in-game albedo. The converter brightens raw
# glTF colours, so they are inverted here to land on the intended values.
# --------------------------------------------------------------------------

def authored(target_rgb):
    return tuple(
        min(1.0, (max(0.0, c) / 1.15) ** 1.6) for c in target_rgb)


STONE = authored((0.30, 0.305, 0.34))
STONE_DARK = authored((0.115, 0.12, 0.14))
STONE_LIGHT = authored((0.44, 0.44, 0.47))
IRON = authored((0.16, 0.155, 0.15))
WOOD = authored((0.18, 0.138, 0.108))
WOOD_DARK = authored((0.09, 0.07, 0.055))
EARTH = authored((0.19, 0.172, 0.128))
WARM = authored((0.95, 0.62, 0.24))

STEEL = authored((0.42, 0.45, 0.52))
STEEL_DARK = authored((0.17, 0.18, 0.21))
GOLD = authored((0.66, 0.50, 0.20))
BLADE = authored((0.75, 0.78, 0.83))
CLOTH_RED = authored((0.38, 0.085, 0.075))
LEATHER = authored((0.22, 0.15, 0.10))
VOID = authored((0.02, 0.02, 0.025))

SKIN_DEAD = authored((0.35, 0.42, 0.30))
CLOTH_RAG = authored((0.15, 0.135, 0.115))
BONE = authored((0.55, 0.52, 0.42))
DARK = authored((0.05, 0.05, 0.055))


# --------------------------------------------------------------------------
# Primitive generators (closed, outward winding, game space)
# --------------------------------------------------------------------------

def box_data(sx, sy, sz):
    hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
    verts = [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, hy, -hz), (-hx, hy, -hz),
             (-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]
    faces = [(0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4),
             (3, 7, 6, 2), (0, 4, 7, 3), (1, 2, 6, 5)]
    return verts, faces


def cyl_data(r1, r2, depth, seg):
    verts = []
    faces = []
    y0, y1 = -depth * 0.5, depth * 0.5
    for i in range(seg):
        a = 2.0 * PI * i / seg
        verts.append((r1 * math.cos(a), y0, r1 * math.sin(a)))
    if r2 < 1e-6:
        apex = len(verts)
        verts.append((0.0, y1, 0.0))
        for i in range(seg):
            j = (i + 1) % seg
            faces.append((i, apex, j))
    else:
        for i in range(seg):
            a = 2.0 * PI * i / seg
            verts.append((r2 * math.cos(a), y1, r2 * math.sin(a)))
        for i in range(seg):
            j = (i + 1) % seg
            faces.append((i, seg + i, seg + j, j))
        faces.append(tuple(range(seg, 2 * seg)))
    faces.append(tuple(range(seg))[::-1])
    return verts, faces


def sphere_data(r, u=10, v=6):
    verts = [(0.0, r, 0.0)]
    for iy in range(1, v):
        theta = PI * iy / v
        y = r * math.cos(theta)
        rr = r * math.sin(theta)
        for ix in range(u):
            phi = 2.0 * PI * ix / u
            verts.append((rr * math.cos(phi), y, rr * math.sin(phi)))
    verts.append((0.0, -r, 0.0))

    faces = []
    top = 0
    bot = len(verts) - 1
    ring = 1
    for ix in range(u):
        faces.append((top, ring + (ix + 1) % u, ring + ix))
    for iy in range(v - 2):
        s0 = ring + iy * u
        s1 = s0 + u
        for ix in range(u):
            a = s0 + ix
            b = s0 + (ix + 1) % u
            c = s1 + (ix + 1) % u
            d = s1 + ix
            faces.append((a, b, c, d))
    s = ring + (v - 2) * u
    for ix in range(u):
        faces.append((bot, s + ix, s + (ix + 1) % u))
    return verts, faces


def torus_data(major_r, tube_r, seg=16, tube_seg=6):
    verts = []
    faces = []
    for i in range(seg):
        a = 2.0 * PI * i / seg
        ca, sa = math.cos(a), math.sin(a)
        for j in range(tube_seg):
            b = 2.0 * PI * j / tube_seg
            rr = major_r + tube_r * math.cos(b)
            verts.append((rr * ca, tube_r * math.sin(b), rr * sa))
    for i in range(seg):
        ni = (i + 1) % seg
        for j in range(tube_seg):
            nj = (j + 1) % tube_seg
            a = i * tube_seg + j
            b = ni * tube_seg + j
            c = ni * tube_seg + nj
            d = i * tube_seg + nj
            faces.append((a, b, c, d))
    return verts, faces


def _flip_faces(faces):
    return [tuple(reversed(f)) for f in faces]


def _signed_volume(verts, faces):
    total = 0.0
    for f in faces:
        if len(f) < 3:
            continue
        v0 = verts[f[0]]
        for k in range(1, len(f) - 1):
            v1 = verts[f[k]]
            v2 = verts[f[k + 1]]
            total += (v0[0] * (v1[1] * v2[2] - v1[2] * v2[1])
                      - v0[1] * (v1[0] * v2[2] - v1[2] * v2[0])
                      + v0[2] * (v1[0] * v2[1] - v1[1] * v2[0]))
    return total / 6.0


# --------------------------------------------------------------------------
# Builder: batches geometry per material and emits one object per material.
# --------------------------------------------------------------------------

class Builder:
    def __init__(self):
        self.mats = {}
        self.geo = {}
        self.stack = [Matrix.Identity(4)]
        # Optional rig: list of (name, parent, head, tail) in game space. Only
        # the knight uses it; other assets stay static meshes.
        self.rig = None
        self.armature = None

    def material(self, name, target_rgb, roughness=0.85):
        self.mats[name] = (authored(target_rgb), roughness)

    def push(self, matrix):
        self.stack.append(self.stack[-1] @ matrix)

    def pop(self):
        self.stack.pop()

    def _add(self, matname, verts, faces, bone=None):
        if _signed_volume(verts, faces) < 0.0:
            faces = _flip_faces(faces)
        bucket = self.geo.setdefault(matname, [[], [], []])
        base = len(bucket[0])
        bucket[0].extend(verts)
        bucket[1].extend([tuple(i + base for i in f) for f in faces])
        bucket[2].extend([bone] * len(verts))

    def _place(self, mat, verts, loc, rot, scale):
        M = (self.stack[-1]
             @ Matrix.Translation(Vector(loc))
             @ Euler(rot, 'XYZ').to_matrix().to_4x4()
             @ Matrix.Diagonal(Vector((scale[0], scale[1], scale[2], 1.0))))
        return [tuple(M @ Vector(v)) for v in verts]

    def box(self, mat, size, loc=(0, 0, 0), rot=(0, 0, 0), bone=None):
        v, f = box_data(*size)
        self._add(mat, self._place(mat, v, loc, rot, (1, 1, 1)), f, bone)

    def cyl(self, mat, r1, r2, depth, loc=(0, 0, 0), rot=(0, 0, 0),
            seg=10, scale=(1, 1, 1), bone=None):
        v, f = cyl_data(r1, r2, depth, seg)
        self._add(mat, self._place(mat, v, loc, rot, scale), f, bone)

    def sphere(self, mat, r, loc=(0, 0, 0), scale=(1, 1, 1), rot=(0, 0, 0),
               u=10, v=6, bone=None):
        verts, faces = sphere_data(r, u, v)
        self._add(mat, self._place(mat, verts, loc, rot, scale), faces, bone)

    def torus(self, mat, major_r, tube_r, loc=(0, 0, 0), rot=(0, 0, 0),
              seg=16, tube_seg=6, bone=None):
        verts, faces = torus_data(major_r, tube_r, seg, tube_seg)
        self._add(mat, self._place(mat, verts, loc, rot, (1, 1, 1)), faces, bone)

    def bounds(self):
        lo = [1e9, 1e9, 1e9]
        hi = [-1e9, -1e9, -1e9]
        for bucket in self.geo.values():
            for v in bucket[0]:
                for i in range(3):
                    lo[i] = min(lo[i], v[i])
                    hi[i] = max(hi[i], v[i])
        return lo, hi

    def object_count(self):
        return len(self.geo)

    def triangle_count(self):
        total = 0
        for bucket in self.geo.values():
            for f in bucket[1]:
                total += max(0, len(f) - 2)
        return total

    def emit(self, prefix):
        """Create one Blender object per material (Z-up, -Y forward)."""
        to_blender = Matrix.Rotation(PI * 0.5, 4, 'X')
        arm_obj = None

        if self.rig:
            arm_data = bpy.data.armatures.new('%s_armature' % prefix)
            arm_obj = bpy.data.objects.new('%s_armature' % prefix, arm_data)
            bpy.context.collection.objects.link(arm_obj)
            bpy.context.view_layer.objects.active = arm_obj
            bpy.ops.object.mode_set(mode='EDIT')
            for name, parent, head, tail in self.rig:
                bone = arm_data.edit_bones.new(name)
                bone.head = to_blender @ Vector(head)
                bone.tail = to_blender @ Vector(tail)
                if parent:
                    bone.parent = arm_data.edit_bones[parent]
            bpy.ops.object.mode_set(mode='OBJECT')
            self.armature = arm_obj

        objects = []
        for matname, bucket in self.geo.items():
            verts, faces, bones = bucket
            mesh = bpy.data.meshes.new('%s_%s' % (prefix, matname))
            mesh.from_pydata([tuple(to_blender @ Vector(v)) for v in verts],
                             [], faces)
            mesh.validate()
            mesh.update()

            color, roughness = self.mats[matname]
            material = bpy.data.materials.new('%s_%s' % (prefix, matname))
            material.use_nodes = True
            bsdf = material.node_tree.nodes.get('Principled BSDF')
            if bsdf is not None:
                bsdf.inputs['Base Color'].default_value = (*color, 1.0)
                bsdf.inputs['Roughness'].default_value = roughness
            # Workbench preview shows the intended in-game colour.
            material.diffuse_color = (*_final_color(color), 1.0)
            mesh.materials.append(material)

            ob = bpy.data.objects.new('%s_%s' % (prefix, matname), mesh)
            bpy.context.collection.objects.link(ob)

            if arm_obj is not None:
                groups = {}
                for index, bone in enumerate(bones):
                    if bone:
                        groups.setdefault(bone, []).append(index)
                for bone, indices in groups.items():
                    vg = ob.vertex_groups.new(name=bone)
                    vg.add(indices, 1.0, 'REPLACE')
                modifier = ob.modifiers.new('Armature', 'ARMATURE')
                modifier.object = arm_obj
                ob.parent = arm_obj

            objects.append(ob)
        return objects


def _final_color(authored_rgb):
    # Mirrors tools/glb_to_model.py brighten(): preview the post-conversion look.
    return tuple(min(1.0, (max(0.0, c) ** (1.0 / 1.6)) * 1.15)
                 for c in authored_rgb)


# --------------------------------------------------------------------------
# Assets
# --------------------------------------------------------------------------

def build_headstone_a(b):
    b.material('stone', (0.30, 0.305, 0.34), 0.88)
    b.material('inset', (0.085, 0.088, 0.10), 0.95)
    b.box('stone', (0.90, 0.14, 0.34), (0, 0.07, 0))
    b.box('stone', (0.78, 0.90, 0.16), (0, 0.50, 0))
    b.cyl('stone', 0.39, 0.39, 0.16, (0, 0.95, 0), (PI * 0.5, 0, 0), 16)
    b.box('inset', (0.075, 0.52, 0.035), (0, 0.56, 0.088))
    b.box('inset', (0.27, 0.075, 0.035), (0, 0.64, 0.088))


def build_headstone_b(b):
    b.material('stone', (0.285, 0.29, 0.325), 0.88)
    b.material('inset', (0.085, 0.088, 0.10), 0.95)
    b.box('stone', (0.88, 0.14, 0.32), (0, 0.07, 0))
    b.box('stone', (0.66, 0.78, 0.15), (0, 0.44, 0))
    b.cyl('stone', 0.43, 0.0, 0.44, (0, 1.05, 0), (0, PI * 0.25, 0), 4)
    b.box('inset', (0.065, 0.44, 0.03), (0, 0.50, 0.082))
    b.box('inset', (0.22, 0.065, 0.03), (0, 0.56, 0.082))


def build_cross(b):
    b.material('stone', (0.30, 0.305, 0.34), 0.9)
    b.material('moss', (0.13, 0.155, 0.10), 0.95)
    b.box('moss', (0.46, 0.16, 0.46), (0, 0.08, 0))
    b.box('stone', (0.17, 1.40, 0.15), (0, 0.86, 0))
    b.box('stone', (0.68, 0.16, 0.14), (0, 1.20, 0))
    b.torus('stone', 0.235, 0.048, (0, 1.20, 0), (PI * 0.5, 0, 0), 20, 6)


def build_tree(b, seed=7):
    b.material('wood', (0.18, 0.138, 0.108), 0.95)
    b.material('woodDark', (0.10, 0.078, 0.062), 0.96)
    rng = random.Random(seed)

    def limb(base, direction, length, radius, depth):
        d = Vector(direction).normalized()
        end = Vector(base) + d * length
        mid = (Vector(base) + end) * 0.5
        rot = Vector((0, 1, 0)).rotation_difference(d).to_euler()
        mat = 'wood' if depth > 0 else 'woodDark'
        b.cyl(mat, radius, radius * 0.55, length, tuple(mid), tuple(rot), 7)
        if depth <= 0:
            return
        children = rng.randint(2, 3)
        for i in range(children):
            yaw = rng.uniform(0, 2 * PI)
            tilt = rng.uniform(0.35, 0.75)
            nd = Vector((math.sin(tilt) * math.cos(yaw),
                         math.cos(tilt),
                         math.sin(tilt) * math.sin(yaw)))
            nd = (d * 0.35 + nd).normalized()
            limb(end, nd, length * rng.uniform(0.58, 0.72),
                 radius * 0.55, depth - 1)

    limb((0, 0, 0), (0.05, 1.0, 0.03), 2.3, 0.21, 3)
    for i in range(3):
        a = 2 * PI * i / 3 + 0.4
        limb((0, 0.05, 0), (math.cos(a) * 0.9, -0.35, math.sin(a) * 0.9),
             0.62, 0.13, 1)


def build_crypt(b):
    b.material('stone', (0.30, 0.305, 0.34), 0.9)
    b.material('stoneLight', (0.40, 0.40, 0.42), 0.86)
    b.material('void', (0.045, 0.05, 0.06), 1.0)
    b.material('roof', (0.17, 0.175, 0.195), 0.92)

    b.box('stone', (3.10, 0.22, 2.40), (0, 0.11, 0))
    b.box('stone', (2.40, 1.40, 1.80), (0, 0.92, 0))
    for sx in (-1, 1):
        for sz in (-1, 1):
            b.cyl('stoneLight', 0.115, 0.10, 1.55,
                  (sx * 1.12, 0.90, sz * 0.82), (0, 0, 0), 8)
    b.box('void', (0.82, 1.05, 0.10), (0, 0.55, 0.905))
    b.cyl('void', 0.41, 0.41, 0.10, (0, 1.08, 0.905), (PI * 0.5, 0, 0), 12)
    b.cyl('roof', 1.85, 0.0, 0.88, (0, 2.06, 0), (0, PI * 0.25, 0), 4)
    b.box('stoneLight', (0.55, 0.16, 0.35), (0, 0.08, 1.32))
    b.box('stoneLight', (0.45, 0.12, 0.28), (0, 0.22, 1.24))


def build_fence(b):
    b.material('iron', (0.16, 0.155, 0.15), 0.85)
    b.material('rust', (0.24, 0.14, 0.09), 0.95)
    b.box('iron', (2.60, 0.06, 0.05), (0, 0.56, 0))
    b.box('iron', (2.60, 0.05, 0.045), (0, 1.04, 0))
    for i in range(7):
        x = -1.20 + i * 0.40
        b.box('iron', (0.045, 1.18, 0.045), (x, 0.60, 0))
        b.cyl('iron', 0.05, 0.0, 0.16, (x, 1.27, 0), (0, PI * 0.25, 0), 4)
    for sx in (-1, 1):
        b.box('rust', (0.10, 1.36, 0.10), (sx * 1.30, 0.68, 0))
        b.sphere('rust', 0.075, (sx * 1.30, 1.38, 0), u=8, v=5)


def build_obelisk(b):
    b.material('stone', (0.30, 0.305, 0.34), 0.9)
    b.material('break', (0.20, 0.19, 0.19), 0.95)
    b.box('stone', (0.86, 0.28, 0.86), (0, 0.14, 0))
    b.box('stone', (0.62, 0.16, 0.62), (0, 0.36, 0))
    b.cyl('stone', 0.27, 0.155, 1.95, (0, 1.42, 0), (0, PI * 0.25, 0), 4)
    b.box('break', (0.26, 0.07, 0.24), (0.01, 2.36, 0.02), (0.20, 0.10, 0))
    b.box('stone', (0.34, 0.14, 0.28), (0.04, 2.40, 0.02), (0.30, 0.06, 0.04))
    b.box('stone', (0.26, 0.20, 0.40), (0.62, 0.13, 0.34),
          (0.15, 0.55, 0.30))


def build_lantern(b):
    b.material('stone', (0.30, 0.305, 0.34), 0.9)
    b.material('stoneLight', (0.40, 0.40, 0.42), 0.86)
    b.material('flame', (0.95, 0.62, 0.24), 0.4)
    b.box('stone', (0.54, 0.14, 0.54), (0, 0.07, 0))
    b.cyl('stone', 0.10, 0.085, 0.55, (0, 0.42, 0), seg=8)
    b.box('stoneLight', (0.40, 0.06, 0.40), (0, 0.72, 0))
    for sx in (-1, 1):
        b.box('stone', (0.06, 0.30, 0.30), (sx * 0.17, 0.90, 0))
    for sz in (-1, 1):
        b.box('stone', (0.40, 0.30, 0.05), (0, 0.90, sz * 0.175))
    b.box('flame', (0.22, 0.24, 0.22), (0, 0.90, 0))
    b.cyl('stone', 0.37, 0.0, 0.24, (0, 1.20, 0), (0, PI * 0.25, 0), 4)
    b.box('stone', (0.10, 0.10, 0.10), (0, 1.36, 0))
    b.sphere('stoneLight', 0.06, (0, 1.43, 0), u=8, v=5)


def build_pillar(b):
    b.material('stone', (0.30, 0.305, 0.34), 0.9)
    b.material('rune', (0.46, 0.45, 0.42), 0.8)
    b.box('stone', (0.96, 0.28, 0.96), (0, 0.14, 0))
    b.box('stone', (0.80, 0.14, 0.80), (0, 0.35, 0))
    b.cyl('stone', 0.31, 0.265, 2.15, (0, 1.50, 0), seg=12)
    for y in (0.72, 1.42, 2.10):
        b.cyl('rune', 0.325, 0.325, 0.09, (0, y, 0), seg=12)
    b.box('stone', (0.88, 0.18, 0.88), (0, 2.62, 0))
    b.box('stone', (0.62, 0.16, 0.62), (0, 2.79, 0))
    for sx in (-1, 1):
        for sz in (-1, 1):
            b.sphere('rune', 0.055, (sx * 0.30, 2.70, sz * 0.30), u=6, v=4)


def build_pillar_broken(b):
    b.material('stone', (0.295, 0.30, 0.335), 0.9)
    b.material('rune', (0.44, 0.43, 0.40), 0.82)
    b.material('break', (0.19, 0.185, 0.185), 0.95)
    b.box('stone', (0.96, 0.28, 0.96), (0, 0.14, 0))
    b.box('stone', (0.80, 0.14, 0.80), (0, 0.35, 0))
    b.cyl('stone', 0.31, 0.255, 1.15, (0, 0.98, 0), seg=12)
    b.cyl('rune', 0.322, 0.322, 0.09, (0, 0.70, 0), seg=12)
    b.box('break', (0.34, 0.16, 0.30), (0.0, 1.50, 0.0), (0.10, 0.20, 0.05))
    b.box('stone', (0.26, 0.22, 0.24), (0.05, 1.62, 0.03), (0.18, 0.12, 0.08))
    b.box('stone', (0.14, 0.18, 0.13), (-0.14, 1.58, -0.10), (0.30, 0.05, 0.15))
    for i, (x, z, a) in enumerate(((0.62, 0.28, 0.4), (-0.55, 0.42, 1.2),
                                   (0.30, -0.62, 2.1))):
        b.box('stone', (0.22, 0.14, 0.26), (x, 0.07, z), (0.1, a, 0.12))


KNIGHT_BONES = [
    ('Root', None, (0, 0, 0), (0, 0.96, 0)),
    ('Hips', 'Root', (0, 0.96, 0), (0, 1.10, 0)),
    ('Chest', 'Hips', (0, 1.10, 0), (0, 1.50, 0)),
    ('Neck', 'Chest', (0, 1.50, 0), (0, 1.58, 0)),
    ('Head', 'Neck', (0, 1.58, 0), (0, 1.85, 0)),
    ('Shoulder.L', 'Chest', (-0.13, 1.45, 0), (-0.285, 1.45, 0)),
    ('UpperArm.L', 'Shoulder.L', (-0.285, 1.45, 0), (-0.305, 1.13, 0)),
    ('Forearm.L', 'UpperArm.L', (-0.305, 1.13, 0), (-0.325, 0.86, 0)),
    ('Hand.L', 'Forearm.L', (-0.325, 0.86, 0), (-0.335, 0.76, 0)),
    ('Shoulder.R', 'Chest', (0.13, 1.45, 0), (0.285, 1.45, 0)),
    ('UpperArm.R', 'Shoulder.R', (0.285, 1.45, 0), (0.305, 1.13, 0)),
    ('Forearm.R', 'UpperArm.R', (0.305, 1.13, 0), (0.325, 0.86, 0)),
    ('Hand.R', 'Forearm.R', (0.325, 0.86, 0), (0.335, 0.76, 0)),
    ('Thigh.L', 'Hips', (-0.125, 0.96, 0), (-0.13, 0.54, 0)),
    ('Shin.L', 'Thigh.L', (-0.13, 0.54, 0), (-0.13, 0.10, 0)),
    ('Foot.L', 'Shin.L', (-0.13, 0.10, 0), (-0.13, 0.065, 0.22)),
    ('Thigh.R', 'Hips', (0.125, 0.96, 0), (0.13, 0.54, 0)),
    ('Shin.R', 'Thigh.R', (0.13, 0.54, 0), (0.13, 0.10, 0)),
    ('Foot.R', 'Shin.R', (0.13, 0.10, 0), (0.13, 0.065, 0.22)),
    ('Sword', 'Hand.R', (0.335, 0.90, 0.06), (0.335, 0.10, 0.06)),
    ('Shield', 'Forearm.L', (-0.415, 1.05, 0.03), (-0.45, 1.05, 0.03)),
]


def build_knight(b):
    b.material('steel', (0.42, 0.45, 0.52), 0.45)
    b.material('steelDark', (0.17, 0.18, 0.21), 0.55)
    b.material('gold', (0.66, 0.50, 0.20), 0.38)
    b.material('blade', (0.75, 0.78, 0.83), 0.3)
    b.material('cloth', (0.38, 0.085, 0.075), 0.88)
    b.material('leather', (0.22, 0.15, 0.10), 0.9)
    b.material('void', (0.02, 0.02, 0.025), 1.0)

    for s in (-1, 1):
        side = 'L' if s < 0 else 'R'
        x = s * 0.13
        b.box('steelDark', (0.17, 0.13, 0.32), (x, 0.065, 0.03),
              bone='Foot.' + side)
        b.cyl('steel', 0.085, 0.072, 0.40, (x, 0.33, 0), seg=8,
              bone='Shin.' + side)
        b.sphere('steelDark', 0.092, (x, 0.54, 0.015), (1, 0.85, 1), u=8, v=5,
                 bone='Shin.' + side)
        b.cyl('steel', 0.097, 0.082, 0.38, (s * 0.125, 0.75, 0), seg=8,
              bone='Thigh.' + side)
    b.box('steelDark', (0.36, 0.18, 0.24), (0, 0.96, 0), bone='Hips')
    b.box('leather', (0.385, 0.06, 0.26), (0, 1.04, 0), bone='Hips')
    b.box('gold', (0.075, 0.075, 0.05), (0, 1.04, 0.135), bone='Hips')

    b.cyl('steel', 0.265, 0.215, 0.46, (0, 1.28, 0), seg=8,
          scale=(1, 1, 0.74), bone='Chest')
    b.box('gold', (0.085, 0.34, 0.02), (0, 1.30, 0.145), bone='Chest')
    b.box('gold', (0.30, 0.05, 0.02), (0, 1.19, 0.145), bone='Chest')

    for s in (-1, 1):
        side = 'L' if s < 0 else 'R'
        b.sphere('steel', 0.135, (s * 0.285, 1.45, 0), (1.15, 0.82, 1),
                 u=10, v=6, bone='Shoulder.' + side)
        b.cyl('steelDark', 0.066, 0.060, 0.34, (s * 0.305, 1.28, 0.01),
              seg=7, bone='UpperArm.' + side)
        b.cyl('steel', 0.062, 0.054, 0.30, (s * 0.315, 1.00, 0.03),
              seg=7, bone='Forearm.' + side)
        b.box('leather', (0.095, 0.10, 0.095), (s * 0.325, 0.83, 0.04),
              bone='Hand.' + side)

    b.cyl('steelDark', 0.072, 0.072, 0.10, (0, 1.55, 0), seg=8, bone='Neck')
    b.sphere('steel', 0.148, (0, 1.66, 0), (1, 1.04, 1.04), u=12, v=8,
             bone='Head')
    b.box('steelDark', (0.205, 0.085, 0.06), (0, 1.63, 0.12), bone='Head')
    b.box('void', (0.165, 0.016, 0.014), (0, 1.645, 0.152), bone='Head')
    b.box('cloth', (0.035, 0.10, 0.24), (0, 1.83, -0.02), bone='Head')
    b.box('cloth', (0.030, 0.08, 0.17), (0, 1.77, -0.16), bone='Head')
    b.box('cloth', (0.026, 0.06, 0.11), (0, 1.70, -0.26), bone='Head')

    b.box('cloth', (0.40, 0.78, 0.03), (0, 1.12, -0.18), (0.09, 0, 0),
          bone='Chest')
    b.box('cloth', (0.46, 0.32, 0.03), (0, 0.64, -0.22), (0.05, 0, 0),
          bone='Hips')

    b.cyl('leather', 0.023, 0.023, 0.15, (0.335, 0.88, 0.06), seg=6,
          bone='Sword')
    b.sphere('gold', 0.034, (0.335, 0.96, 0.06), u=6, v=4, bone='Sword')
    b.box('gold', (0.245, 0.05, 0.05), (0.335, 0.805, 0.06), bone='Sword')
    b.box('blade', (0.055, 0.72, 0.014), (0.335, 0.43, 0.06), bone='Sword')
    b.cyl('blade', 0.039, 0.0, 0.12, (0.335, 0.01, 0.06),
          (0, PI * 0.25, 0), 4, bone='Sword')

    b.cyl('steelDark', 0.27, 0.27, 0.055, (-0.415, 1.05, 0.03),
          (0, 0, PI * 0.5), 14, bone='Shield')
    b.torus('gold', 0.255, 0.022, (-0.445, 1.05, 0.03),
            (0, 0, PI * 0.5), 18, 5, bone='Shield')
    b.sphere('gold', 0.055, (-0.45, 1.05, 0.03), (0.55, 1, 1), u=8, v=5,
             bone='Shield')

    b.rig = KNIGHT_BONES


def _pose_key(arm, frame, rotations, hips_offset=None):
    """Keyframe pose-bone local rotations (degrees) and the hips offset."""
    for name, rot in rotations.items():
        pb = arm.pose.bones.get(name)
        if pb is None:
            continue
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = Euler(
            tuple(math.radians(v) for v in rot), 'XYZ').to_quaternion()
        pb.keyframe_insert('rotation_quaternion', frame=frame)
    if hips_offset is not None:
        pb = arm.pose.bones['Hips']
        pb.location = Vector((0.0, hips_offset, 0.0))
        pb.keyframe_insert('location', frame=frame)


def _walk_pose(sign):
    return {
        'Thigh.L': (-25.0 * sign, 0, 0),
        'Thigh.R': (25.0 * sign, 0, 0),
        'Shin.L': (10.0 if sign > 0 else 35.0, 0, 0),
        'Shin.R': (35.0 if sign > 0 else 10.0, 0, 0),
        'Foot.L': (-8.0 if sign > 0 else -15.0, 0, 0),
        'Foot.R': (-15.0 if sign > 0 else -8.0, 0, 0),
        'UpperArm.L': (20.0 * sign, 0, 0),
        'UpperArm.R': (-20.0 * sign, 0, 0),
        'Forearm.L': (10.0, 0, 0),
        'Forearm.R': (10.0, 0, 0),
        'Chest': (0, 4.0 * sign, 0),
        'Head': (0, -3.0 * sign, 0),
    }


def _run_pose(sign):
    return {
        'Thigh.L': (-40.0 * sign, 0, 0),
        'Thigh.R': (40.0 * sign, 0, 0),
        'Shin.L': (20.0 if sign > 0 else 60.0, 0, 0),
        'Shin.R': (60.0 if sign > 0 else 20.0, 0, 0),
        'Foot.L': (-10.0 if sign > 0 else -20.0, 0, 0),
        'Foot.R': (-20.0 if sign > 0 else -10.0, 0, 0),
        'UpperArm.L': (35.0 * sign, 0, 0),
        'UpperArm.R': (-35.0 * sign, 0, 0),
        'Forearm.L': (55.0, 0, 0),
        'Forearm.R': (55.0, 0, 0),
        'Chest': (8.0, 6.0 * sign, 0),
        'Head': (-4.0, -4.0 * sign, 0),
    }


def build_knight_actions(arm):
    """Author the six locomotion/combat clips and expose them as NLA tracks."""
    scene = bpy.context.scene
    scene.render.fps = 30
    scene.frame_start = 0
    scene.frame_end = 60
    arm.animation_data_create()

    clips = {
        'Idle': (60, [
            (0, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                 'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0)}, 0.0),
            (30, {'Chest': (1.5, 0, 0.8), 'Head': (-1.2, 2.0, 0),
                  'UpperArm.L': (2.0, 0, 0), 'UpperArm.R': (-2.0, 0, 0)}, 0.008),
            (60, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                  'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0)}, 0.0),
        ]),
        'Walk': (30, [
            (0, _walk_pose(1.0), -0.010),
            (7, {'Thigh.L': (0, 0, 0), 'Thigh.R': (0, 0, 0),
                 'Shin.L': (8, 0, 0), 'Shin.R': (8, 0, 0),
                 'Foot.L': (-4, 0, 0), 'Foot.R': (-4, 0, 0),
                 'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                 'Forearm.L': (10, 0, 0), 'Forearm.R': (10, 0, 0),
                 'Chest': (0, 0, 0), 'Head': (0, 0, 0)}, 0.012),
            (15, _walk_pose(-1.0), -0.010),
            (22, {'Thigh.L': (0, 0, 0), 'Thigh.R': (0, 0, 0),
                  'Shin.L': (8, 0, 0), 'Shin.R': (8, 0, 0),
                  'Foot.L': (-4, 0, 0), 'Foot.R': (-4, 0, 0),
                  'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                  'Forearm.L': (10, 0, 0), 'Forearm.R': (10, 0, 0),
                  'Chest': (0, 0, 0), 'Head': (0, 0, 0)}, 0.012),
            (30, _walk_pose(1.0), -0.010),
        ]),
        'Run': (18, [
            (0, _run_pose(1.0), 0.000),
            (5, {'Thigh.L': (-10, 0, 0), 'Thigh.R': (10, 0, 0),
                 'Shin.L': (25, 0, 0), 'Shin.R': (25, 0, 0),
                 'Foot.L': (-10, 0, 0), 'Foot.R': (-10, 0, 0),
                 'UpperArm.L': (10, 0, 0), 'UpperArm.R': (-10, 0, 0),
                 'Forearm.L': (55, 0, 0), 'Forearm.R': (55, 0, 0),
                 'Chest': (8, 0, 0), 'Head': (-4, 0, 0)}, 0.03),
            (9, _run_pose(-1.0), 0.000),
            (14, {'Thigh.L': (-10, 0, 0), 'Thigh.R': (10, 0, 0),
                  'Shin.L': (25, 0, 0), 'Shin.R': (25, 0, 0),
                  'Foot.L': (-10, 0, 0), 'Foot.R': (-10, 0, 0),
                  'UpperArm.L': (10, 0, 0), 'UpperArm.R': (-10, 0, 0),
                  'Forearm.L': (55, 0, 0), 'Forearm.R': (55, 0, 0),
                  'Chest': (8, 0, 0), 'Head': (-4, 0, 0)}, 0.03),
            (18, _run_pose(1.0), 0.000),
        ]),
        'Attack': (12, [
            (0, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                 'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                 'Forearm.R': (0, 0, 0)}, 0.0),
            (3, {'Chest': (-4, -20, 0), 'Head': (0, -10, 0),
                 'UpperArm.L': (-10, 0, 0), 'UpperArm.R': (40, 0, -50),
                 'Forearm.R': (-30, 0, 0)}, 0.005),
            (6, {'Chest': (6, 25, 0), 'Head': (0, 12, 0),
                 'UpperArm.L': (20, 0, 0), 'UpperArm.R': (-70, 0, 30),
                 'Forearm.R': (-10, 0, 0)}, -0.01),
            (9, {'Chest': (2, 12, 0), 'Head': (0, 6, 0),
                 'UpperArm.L': (8, 0, 0), 'UpperArm.R': (-35, 0, 40),
                 'Forearm.R': (10, 0, 0)}, 0.0),
            (12, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                  'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                  'Forearm.R': (0, 0, 0)}, 0.0),
        ]),
        'Cast': (12, [
            (0, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                 'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                 'Forearm.R': (0, 0, 0)}, 0.0),
            (4, {'Chest': (0, -8, 0), 'Head': (0, -4, 0),
                 'UpperArm.L': (-6, 0, 0), 'UpperArm.R': (-40, 0, 10),
                 'Forearm.R': (-50, 0, 0)}, 0.005),
            (7, {'Chest': (5, 8, 0), 'Head': (0, 6, 0),
                 'UpperArm.L': (15, 0, 0), 'UpperArm.R': (-85, 0, 0),
                 'Forearm.R': (-5, 0, 0)}, -0.005),
            (12, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                  'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                  'Forearm.R': (0, 0, 0)}, 0.0),
        ]),
        'Hit': (9, [
            (0, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                 'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                 'Shin.L': (0, 0, 0), 'Shin.R': (0, 0, 0)}, 0.0),
            (2, {'Chest': (-12, 0, 0), 'Head': (-15, 0, 0),
                 'UpperArm.L': (20, 0, 10), 'UpperArm.R': (15, 0, -10),
                 'Shin.L': (12, 0, 0), 'Shin.R': (12, 0, 0)}, -0.03),
            (5, {'Chest': (-5, 0, 0), 'Head': (-6, 0, 0),
                 'UpperArm.L': (8, 0, 4), 'UpperArm.R': (6, 0, -4),
                 'Shin.L': (5, 0, 0), 'Shin.R': (5, 0, 0)}, -0.012),
            (9, {'Chest': (0, 0, 0), 'Head': (0, 0, 0),
                 'UpperArm.L': (0, 0, 0), 'UpperArm.R': (0, 0, 0),
                 'Shin.L': (0, 0, 0), 'Shin.R': (0, 0, 0)}, 0.0),
        ]),
    }

    for name, (length, keys) in clips.items():
        action = bpy.data.actions.new(name)
        action.use_fake_user = True
        arm.animation_data.action = action

        for pb in arm.pose.bones:
            pb.rotation_mode = 'QUATERNION'
            pb.rotation_quaternion = (1.0, 0.0, 0.0, 0.0)
            pb.location = (0.0, 0.0, 0.0)

        for frame, rotations, hips_offset in keys:
            _pose_key(arm, frame, rotations, hips_offset)

        track = arm.animation_data.nla_tracks.new()
        track.name = name
        strip = track.strips.new(name, 0, action)
        if len(action.slots) > 0:
            strip.action_slot = action.slots[0]
        strip.action_frame_start = 0
        strip.action_frame_end = length
        arm.animation_data.action = None

    for pb in arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
        pb.rotation_quaternion = (1.0, 0.0, 0.0, 0.0)
        pb.location = (0.0, 0.0, 0.0)



def build_ritual_pylon(b):
    b.material('stone', (0.115, 0.12, 0.14), 0.92)
    b.material('stoneLight', (0.22, 0.225, 0.25), 0.86)
    b.material('rune', (0.10, 0.35, 0.40), 0.50)
    b.material('crystal', (0.35, 0.90, 0.95), 0.25)

    # Stepped stone plinth.
    b.box('stone', (1.60, 0.28, 1.60), (0, 0.14, 0))
    b.box('stoneLight', (1.22, 0.20, 1.22), (0, 0.38, 0))
    b.box('stone', (0.88, 0.34, 0.88), (0, 0.65, 0))
    b.box('stoneLight', (0.62, 0.10, 0.62), (0, 0.87, 0))

    # Three weathered fins cradle the spire.
    for i in range(3):
        a = 2.0 * PI * i / 3.0 + 0.3
        b.box('stone', (0.22, 2.05, 0.58),
              (math.sin(a) * 0.55, 1.55, math.cos(a) * 0.55), (0, a, 0))
        b.box('rune', (0.24, 0.08, 0.60),
              (math.sin(a) * 0.55, 1.06, math.cos(a) * 0.55), (0, a, 0))

    # Collar under the crystal.
    b.box('stoneLight', (0.74, 0.16, 0.74), (0, 2.50, 0))
    b.box('stone', (0.56, 0.12, 0.56), (0, 2.63, 0))

    # Faceted crystal spire, apex at about 3.63 m.
    b.cyl('crystal', 0.34, 0.0, 1.15, (0, 3.05, 0), (0, PI * 0.25, 0), 4)
    for i in range(3):
        a = 2.0 * PI * i / 3.0 + 0.6
        b.cyl('crystal', 0.10, 0.0, 0.42,
              (math.sin(a) * 0.28, 2.70, math.cos(a) * 0.28), (0, 0, 0), 4)


def build_zombie(b, seed=11):
    b.material('skin', (0.35, 0.42, 0.30), 0.9)
    b.material('rag', (0.15, 0.135, 0.115), 0.96)
    b.material('dark', (0.05, 0.05, 0.055), 1.0)
    b.material('bone', (0.55, 0.52, 0.42), 0.8)
    rng = random.Random(seed)

    for s in (-1, 1):
        b.box('rag', (0.16, 0.11, 0.30), (s * 0.12, 0.055, 0.05))
        b.cyl('skin', 0.062, 0.075, 0.36, (s * 0.12, 0.27, 0), seg=7)
        b.sphere('skin', 0.08, (s * 0.12, 0.47, 0.01), (1, 0.85, 1), u=7, v=4)
        b.cyl('skin', 0.086, 0.072, 0.36, (s * 0.117, 0.64, 0), seg=7)
    b.box('rag', (0.35, 0.17, 0.25), (0, 0.86, 0))

    lean = (Matrix.Translation(Vector((0, 0.92, 0)))
            @ Matrix.Rotation(0.30, 4, 'X')
            @ Matrix.Translation(Vector((0, -0.92, 0))))
    b.push(lean)

    b.cyl('skin', 0.225, 0.255, 0.50, (0, 1.10, 0), seg=8, scale=(1, 1, 0.72))
    for y in (1.00, 1.09, 1.18, 1.27):
        b.box('bone', (0.30 - abs(y - 1.14) * 0.6, 0.028, 0.02), (0, y, 0.135))
    for s in (-1, 1):
        b.sphere('skin', 0.105, (s * 0.245, 1.35, 0.02), (1, 0.88, 1), u=8, v=5)
        # Arms reach forward from the shoulders: upper arm down-forward,
        # forearm continuing straight ahead so the limb stays connected.
        b.cyl('skin', 0.062, 0.056, 0.36, (s * 0.245, 1.295, 0.185),
              (1.90, 0, 0), seg=7)
        b.cyl('skin', 0.056, 0.048, 0.32, (s * 0.245, 1.215, 0.485),
              (1.80, 0, 0), seg=7)
        b.box('skin', (0.095, 0.08, 0.13), (s * 0.245, 1.17, 0.665))

    b.sphere('skin', 0.118, (0, 1.48, 0.10), (0.93, 1.05, 1.0), u=10, v=6)
    b.box('skin', (0.145, 0.075, 0.10), (0, 1.39, 0.135))
    for s in (-1, 1):
        b.box('dark', (0.048, 0.038, 0.02), (s * 0.047, 1.50, 0.198))
    b.box('dark', (0.10, 0.022, 0.02), (0, 1.405, 0.185))

    b.box('rag', (0.30, 0.20, 0.03), (0, 1.08, 0.145), (0.30, 0, 0))

    b.pop()

    for i in range(7):
        a = 2.0 * PI * i / 7 + rng.uniform(-0.15, 0.15)
        r = 0.145
        x = math.cos(a) * r
        z = math.sin(a) * r
        length = rng.uniform(0.28, 0.46)
        b.box('rag', (0.11, length, 0.025), (x, 0.86 - length * 0.5, z),
              (0, a, rng.uniform(-0.12, 0.12)))

    for s in (-1, 1):
        b.box('rag', (0.09, 0.30, 0.02), (s * 0.20, 0.72, 0.02),
              (0, 0.2 * s, 0))


def build_warden(b):
    """Grave warden: 3.6 m heavy armoured charger with a halberd.

    Colour groups: armor, armorDark, cloth, rune (emissive), weapon.
    Authored at real scale; convert with --height 0.
    """
    b.material('armor', (0.21, 0.22, 0.25), 0.50)
    b.material('armorDark', (0.095, 0.10, 0.115), 0.62)
    b.material('cloth', (0.30, 0.065, 0.06), 0.90)
    b.material('rune', (0.95, 0.38, 0.12), 0.30)
    b.material('weapon', (0.62, 0.65, 0.70), 0.35)

    for s in (-1, 1):
        x = s * 0.30
        b.box('armorDark', (0.44, 0.22, 0.74), (x, 0.11, 0.10))
        b.cyl('armor', 0.21, 0.18, 0.78, (x, 0.61, 0), seg=8)
        b.sphere('armorDark', 0.23, (x, 1.06, 0.03), (1, 0.85, 1), u=8, v=5)
        b.cyl('armor', 0.25, 0.21, 0.78, (s * 0.28, 1.52, 0), seg=8)
        b.cyl('armorDark', 0.10, 0.0, 0.30, (x, 1.08, 0.24), (PI * 0.5, 0, 0), 4)

    b.box('armorDark', (0.84, 0.34, 0.54), (0, 2.02, 0))
    b.box('cloth', (0.90, 0.12, 0.60), (0, 2.20, 0))

    b.cyl('armor', 0.62, 0.50, 0.92, (0, 2.72, 0), seg=10, scale=(1, 1, 0.72))
    b.box('armorDark', (0.30, 0.60, 0.06), (0, 2.72, 0.40))
    b.box('rune', (0.22, 0.22, 0.05), (0, 2.80, 0.44), (0, 0, PI * 0.25))

    for s in (-1, 1):
        b.sphere('armor', 0.36, (s * 0.70, 3.04, 0), (1.20, 0.85, 1.12), u=10, v=6)
        b.cyl('armorDark', 0.11, 0.0, 0.42, (s * 0.86, 3.30, 0),
              (0, 0, -s * 0.55), 5)
        b.cyl('armorDark', 0.09, 0.0, 0.34, (s * 0.62, 3.36, 0),
              (0, 0, -s * 0.20), 5)
        b.torus('rune', 0.30, 0.035, (s * 0.70, 2.92, 0), (0, 0, 0), 14, 5)
        b.cyl('armorDark', 0.18, 0.16, 0.70, (s * 0.74, 2.58, 0), seg=8)
        b.cyl('armor', 0.17, 0.15, 0.64, (s * 0.76, 1.98, 0.08), seg=8)
        b.box('armorDark', (0.26, 0.28, 0.28), (s * (0.77 + 0.09 * (s > 0)), 1.58, 0.10))

    b.cyl('armorDark', 0.19, 0.19, 0.20, (0, 3.24, 0), seg=8)
    b.cyl('armor', 0.31, 0.27, 0.50, (0, 3.38, 0), seg=10)
    b.box('armorDark', (0.40, 0.06, 0.08), (0, 3.40, 0.29))
    b.box('armorDark', (0.07, 0.30, 0.08), (0, 3.30, 0.30))
    for s in (-1, 1):
        b.cyl('armorDark', 0.09, 0.0, 0.50, (s * 0.34, 3.52, 0),
              (0, 0, -s * 1.05), 5)

    b.box('cloth', (0.58, 1.35, 0.05), (0, 1.50, 0.36), (0.05, 0, 0))
    b.box('rune', (0.20, 0.20, 0.03), (0, 1.75, 0.41), (0, 0, PI * 0.25))
    b.box('cloth', (1.10, 1.90, 0.06), (0, 2.15, -0.44), (0.07, 0, 0))
    b.box('cloth', (0.50, 0.50, 0.06), (0.50, 1.20, -0.52), (0.07, 0, 0))
    b.box('cloth', (0.44, 0.62, 0.06), (-0.46, 1.10, -0.52), (0.07, 0, 0))

    # Halberd held upright in the right hand. The axe head sits below the
    # pauldron so the two never intersect.
    b.cyl('armorDark', 0.05, 0.05, 3.20, (0.96, 1.60, 0.16), seg=6)
    b.box('weapon', (0.05, 0.60, 0.44), (0.96, 2.35, 0.40))
    b.cyl('weapon', 0.09, 0.0, 0.46, (0.96, 3.43, 0.16), (0, 0, 0), 4)
    b.box('weapon', (0.05, 0.18, 0.28), (0.96, 2.35, -0.08))
    b.box('rune', (0.08, 0.10, 0.12), (0.96, 2.02, 0.16))


def build_lich(b):
    """Lich: 2.2 m robed caster that hovers above the ground.

    Colour groups: robe, robeDark, bone, rune (emissive), staff.
    The hem tapers to a point at y = 0; the game adds the hover offset.
    """
    b.material('robe', (0.13, 0.10, 0.17), 0.92)
    b.material('robeDark', (0.055, 0.045, 0.075), 0.95)
    b.material('bone', (0.55, 0.52, 0.42), 0.78)
    b.material('rune', (0.45, 0.95, 0.35), 0.30)
    b.material('staff', (0.16, 0.12, 0.09), 0.85)

    b.cyl('robe', 0.50, 0.20, 1.30, (0, 0.65, 0), seg=10)
    for i in range(8):
        a = 2.0 * PI * i / 8 + 0.2
        b.box('robeDark', (0.16, 0.30, 0.04),
              (math.cos(a) * 0.47, 0.15, math.sin(a) * 0.47),
              (0, PI * 0.5 - a, 0))

    b.cyl('robe', 0.20, 0.25, 0.52, (0, 1.56, 0), seg=8, scale=(1, 1, 0.75))
    b.box('robeDark', (0.66, 0.14, 0.36), (0, 1.80, 0))
    b.cyl('robeDark', 0.24, 0.33, 0.20, (0, 1.92, -0.02), seg=10)

    # Hood sits behind the skull so the face stays visible from the front.
    b.sphere('robeDark', 0.25, (0, 2.05, -0.09), (1.0, 1.06, 1.0), u=10, v=6)
    b.box('robeDark', (0.46, 0.06, 0.22), (0, 2.24, 0.06), (-0.30, 0, 0))
    b.sphere('bone', 0.17, (0, 1.99, 0.13), (0.92, 1.05, 1.0), u=10, v=6)
    b.box('bone', (0.17, 0.09, 0.10), (0, 1.88, 0.21))
    for s in (-1, 1):
        b.box('rune', (0.06, 0.05, 0.03), (s * 0.065, 2.01, 0.285))
    b.box('robeDark', (0.05, 0.07, 0.03), (0, 1.93, 0.285))

    # Left arm hangs with the wide sleeve end at the wrist; the right arm
    # reaches forward to grip the staff.
    b.cyl('robe', 0.16, 0.09, 0.66, (-0.34, 1.50, 0.04), (0.20, 0, -0.18), seg=7)
    b.box('bone', (0.09, 0.11, 0.10), (-0.40, 1.12, -0.03))
    b.cyl('robe', 0.09, 0.16, 0.60, (0.36, 1.66, 0.20), (1.35, 0, -0.15), seg=7)
    b.box('bone', (0.09, 0.11, 0.10), (0.40, 1.74, 0.55))

    b.cyl('staff', 0.035, 0.035, 2.30, (0.46, 1.15, 0.55), seg=6)
    b.cyl('staff', 0.06, 0.0, 0.22, (0.46, 2.34, 0.55), (0, 0, 0), 5)
    b.torus('staff', 0.17, 0.035, (0.46, 2.46, 0.55), (PI * 0.5, 0, 0), 14, 5)
    b.sphere('rune', 0.10, (0.46, 2.46, 0.55), u=8, v=5)

    # Hover sigil: a rune ring with studs just above the ground plane.
    b.torus('rune', 0.62, 0.03, (0, 0.12, 0), (0, 0, 0), 18, 5)
    for i in range(6):
        a = 2.0 * PI * i / 6
        b.box('rune', (0.07, 0.07, 0.07),
              (math.cos(a) * 0.62, 0.12, math.sin(a) * 0.62), (0, a, PI * 0.25))


def build_boss(b):
    """The Hollow King: 4.6 m skeletal lord with bone wings and a chest core.

    Colour groups: bone, boneDark, crown, core (emissive), cloth.
    """
    b.material('bone', (0.52, 0.49, 0.40), 0.78)
    b.material('boneDark', (0.17, 0.16, 0.14), 0.88)
    b.material('crown', (0.62, 0.47, 0.18), 0.40)
    b.material('core', (0.95, 0.16, 0.30), 0.25)
    b.material('cloth', (0.11, 0.05, 0.09), 0.94)

    for s in (-1, 1):
        x = s * 0.42
        b.box('boneDark', (0.50, 0.20, 0.90), (x, 0.10, 0.14))
        b.cyl('bone', 0.15, 0.19, 0.90, (x, 0.62, 0), seg=7)
        b.sphere('bone', 0.24, (x, 1.12, 0.04), (1, 0.9, 1), u=8, v=5)
        b.cyl('bone', 0.21, 0.17, 0.86, (s * 0.40, 1.58, 0), seg=7)

    b.box('bone', (1.06, 0.42, 0.62), (0, 2.10, 0))
    b.box('cloth', (0.80, 1.30, 0.06), (0, 1.55, 0.34), (0.06, 0, 0))
    b.box('cloth', (0.70, 1.10, 0.06), (0, 1.60, -0.34), (0.06, 0, 0))

    for i in range(6):
        b.box('boneDark', (0.26, 0.14, 0.26), (0, 2.42 + i * 0.20, -0.06))
    for y, r in ((2.62, 0.58), (2.86, 0.66), (3.10, 0.70), (3.34, 0.62)):
        b.torus('bone', r, 0.055, (0, y, 0.02), (0, 0, 0), 16, 5)
    b.box('bone', (0.18, 0.90, 0.10), (0, 2.98, 0.62))

    b.sphere('core', 0.36, (0, 2.98, 0.02), (1, 1.15, 1), u=12, v=8)
    for i in range(4):
        a = PI * 0.25 + i * PI * 0.5
        b.sphere('core', 0.10, (math.cos(a) * 0.52, 2.98, math.sin(a) * 0.52),
                 u=6, v=4)

    for s in (-1, 1):
        b.sphere('bone', 0.40, (s * 0.92, 3.52, 0), (1.15, 0.85, 1.1), u=10, v=6)
        b.cyl('boneDark', 0.13, 0.0, 0.55, (s * 1.10, 3.86, 0),
              (0, 0, -s * 0.50), 5)
        b.cyl('bone', 0.17, 0.14, 0.95, (s * 1.00, 2.98, 0.02), seg=7)
        b.sphere('bone', 0.19, (s * 1.02, 2.46, 0.04), u=8, v=5)
        b.cyl('bone', 0.15, 0.12, 0.92, (s * 1.04, 1.96, 0.16), (-0.30, 0, 0), seg=7)
        b.box('boneDark', (0.30, 0.30, 0.30), (s * 1.06, 1.44, 0.32))
        for k in range(3):
            b.cyl('boneDark', 0.05, 0.0, 0.34,
                  (s * 1.06 + (k - 1) * 0.10, 1.22, 0.36), (PI, 0, 0), 4)

        # Bone wings: four ribs fanning out behind each shoulder.
        for i, (ang, length) in enumerate(((0.95, 1.60), (1.20, 1.45),
                                         (1.45, 1.25), (1.70, 1.00))):
            cx = s * 0.55 + s * math.sin(ang) * length * 0.5
            cy = 3.45 + math.cos(ang) * length * 0.5
            b.cyl('boneDark', 0.075, 0.03, length, (cx, cy, -0.55),
                  (0, 0, -s * ang), 5)

    b.cyl('boneDark', 0.16, 0.16, 0.24, (0, 3.66, 0), seg=8)
    b.sphere('bone', 0.38, (0, 3.98, 0.02), (0.95, 1.05, 1.05), u=12, v=8)
    b.box('bone', (0.44, 0.24, 0.40), (0, 3.74, 0.14))
    # Eye sockets only: LitShapesApp::BuildBoss() adds the two larger glowing
    # eyes in C++, so keeping emissive boxes here would double the highlights.
    for s in (-1, 1):
        b.box('boneDark', (0.14, 0.12, 0.06), (s * 0.15, 4.00, 0.40))
    b.box('boneDark', (0.06, 0.10, 0.05), (0, 3.88, 0.42))

    b.torus('crown', 0.34, 0.05, (0, 4.30, 0), (0, 0, 0), 16, 5)
    for i in range(8):
        a = 2.0 * PI * i / 8
        b.cyl('crown', 0.07, 0.0, 0.30,
              (math.cos(a) * 0.34, 4.48, math.sin(a) * 0.34), (0, 0, 0), 4)

    b.box('cloth', (1.90, 2.60, 0.07), (0, 2.35, -0.62), (0.08, 0, 0))
    for x, h in ((-0.75, 0.70), (-0.25, 0.45), (0.30, 0.60), (0.80, 0.40)):
        b.box('cloth', (0.40, h, 0.07), (x, 1.05 - h * 0.5, -0.78), (0.08, 0, 0))


ASSETS = {
    'headstone_a': build_headstone_a,
    'headstone_b': build_headstone_b,
    'cross': build_cross,
    'tree': build_tree,
    'crypt': build_crypt,
    'fence': build_fence,
    'obelisk': build_obelisk,
    'lantern': build_lantern,
    'pillar': build_pillar,
    'pillar_broken': build_pillar_broken,
    'ritual_pylon': build_ritual_pylon,
    'knight': build_knight,
    'zombie': build_zombie,
    'warden': build_warden,
    'lich': build_lich,
    'boss': build_boss,
}


# --------------------------------------------------------------------------
# Scene helpers
# --------------------------------------------------------------------------

def clear_scene():
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    for block in (bpy.data.meshes, bpy.data.materials, bpy.data.cameras):
        for item in list(block):
            if item.users == 0:
                block.remove(item)


def setup_preview(scene, builder):
    lo, hi = builder.bounds()
    center = Vector(((lo[0] + hi[0]) * 0.5, (lo[1] + hi[1]) * 0.5,
                     (lo[2] + hi[2]) * 0.5))
    size = max(hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2], 0.4)
    dist = size * 2.2

    # Emitted objects live in Blender space (Z up, -Y forward); move the camera
    # through the same rotation so it frames the model from the front-right.
    to_blender = Matrix.Rotation(PI * 0.5, 4, 'X')
    center_b = to_blender @ center
    offset = Vector((dist * 0.55, dist * 0.18, dist * 0.80))
    cam_pos = to_blender @ offset + center_b

    cam_data = bpy.data.cameras.new('preview_cam')
    cam_data.lens = 52.0
    cam = bpy.data.objects.new('preview_cam', cam_data)
    scene.collection.objects.link(cam)
    cam.location = cam_pos
    direction = center_b - cam_pos
    cam.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
    scene.camera = cam

    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.render.resolution_x = 640
    scene.render.resolution_y = 640
    scene.render.resolution_percentage = 100
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = 'PNG'
    try:
        shading = scene.display.shading
        shading.light = 'STUDIO'
        shading.color_type = 'MATERIAL'
        shading.show_shadows = True
        shading.show_cavity = True
        shading.cavity_type = 'BOTH'
        shading.background_type = 'VIEWPORT'
        shading.background_color = (0.10, 0.11, 0.13)
    except Exception as exc:  # pragma: no cover - defensive for API drift
        print('[warn] workbench shading setup failed: %s' % exc)
    return cam


def export_glb(scene, path):
    bpy.ops.export_scene.gltf(filepath=path, export_format='GLB',
                              use_selection=False, export_apply=True,
                              export_yup=True, export_animations=True,
                              export_animation_mode='ACTIONS',
                              export_skins=True, export_force_sampling=True)


def run_asset(name, out_dir, preview_dir):
    builder = Builder()
    ASSETS[name](builder)

    objects = builder.emit(name)
    if builder.armature is not None:
        build_knight_actions(builder.armature)
    tris = builder.triangle_count()
    print('[asset] %-14s objects=%d tris=%d' %
          (name, builder.object_count(), tris))

    out_path = os.path.join(out_dir, name + '.glb')
    export_glb(bpy.context.scene, out_path)

    if preview_dir:
        # Export is done; reset the pose and mute the NLA tracks so the preview
        # shows the bind pose instead of a stacked animation frame.
        if builder.armature is not None and builder.armature.animation_data:
            builder.armature.animation_data.action = None
            for track in builder.armature.animation_data.nla_tracks:
                track.mute = True
            for pb in builder.armature.pose.bones:
                pb.rotation_mode = 'QUATERNION'
                pb.rotation_quaternion = (1.0, 0.0, 0.0, 0.0)
                pb.location = (0.0, 0.0, 0.0)

        setup_preview(bpy.context.scene, builder)
        png = os.path.join(preview_dir, 'blender_%s.png' % name)
        bpy.context.scene.render.filepath = png
        bpy.ops.render.render(write_still=True)
        print('[preview] %s' % png)

    for ob in objects:
        bpy.data.objects.remove(ob, do_unlink=True)
    clear_scene()


def main():
    argv = sys.argv
    argv = argv[argv.index('--') + 1:] if '--' in argv else []

    parser = argparse.ArgumentParser()
    parser.add_argument('--out', default='Models/src/blender')
    parser.add_argument('--preview', default='.screenshots')
    parser.add_argument('--asset', default='all')
    args = parser.parse_args(argv)

    root = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
    out_dir = args.out if os.path.isabs(args.out) else os.path.join(root, args.out)
    preview_dir = (args.preview if os.path.isabs(args.preview)
                   else os.path.join(root, args.preview))
    os.makedirs(out_dir, exist_ok=True)
    if preview_dir:
        os.makedirs(preview_dir, exist_ok=True)

    targets = list(ASSETS) if args.asset == 'all' else [args.asset]
    for target in targets:
        if target not in ASSETS:
            raise SystemExit('unknown asset: %s' % target)
        clear_scene()
        run_asset(target, out_dir, preview_dir)

    print('[done] %d asset(s) written to %s' % (len(targets), out_dir))


if __name__ == '__main__':
    main()

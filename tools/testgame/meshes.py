# SPDX-License-Identifier: Apache-2.0
"""Procedural meshes and a COLLADA 1.4 writer the engine's loader accepts."""
import math

import numpy as np


class Mesh:
    """Triangle soup with per-corner normals and UVs."""

    def __init__(self):
        self.pos, self.nrm, self.uv, self.idx = [], [], [], []

    def grid(self, origin, u_axis, v_axis, nu, nv, uv_scale=1.0):
        """Flat quad split into nu x nv cells; the normal is u x v."""
        o, u, v = (np.asarray(a, float) for a in (origin, u_axis, v_axis))
        n = np.cross(u, v)
        n /= np.linalg.norm(n)
        lu, lv = np.linalg.norm(u), np.linalg.norm(v)
        base = len(self.pos)
        for j in range(nv + 1):
            for i in range(nu + 1):
                self.pos.append(o + u * i / nu + v * j / nv)
                self.nrm.append(n)
                self.uv.append((i / nu * lu * uv_scale, j / nv * lv * uv_scale))
        for j in range(nv):
            for i in range(nu):
                a = base + j * (nu + 1) + i
                b, c, d = a + 1, a + nu + 2, a + nu + 1
                self.idx += [a, b, c, a, c, d]
        return self

    def box(self, size, center=(0, 0, 0), div=1, uv_scale=1.0, inside=False):
        sx, sy, sz = (s / 2 for s in size)
        c = np.asarray(center, float)
        faces = [((-sx, -sy, sz), (2 * sx, 0, 0), (0, 2 * sy, 0)),
                 ((sx, -sy, -sz), (-2 * sx, 0, 0), (0, 2 * sy, 0)),
                 ((sx, -sy, sz), (0, 0, -2 * sz), (0, 2 * sy, 0)),
                 ((-sx, -sy, -sz), (0, 0, 2 * sz), (0, 2 * sy, 0)),
                 ((-sx, sy, sz), (2 * sx, 0, 0), (0, 0, -2 * sz)),
                 ((-sx, -sy, -sz), (2 * sx, 0, 0), (0, 0, 2 * sz))]
        for o, u, v in faces:
            o, u, v = (np.asarray(a, float) for a in (o, u, v))
            if inside:
                o, u = o + u, -u
            self.grid(o + c, u, v, div, div, uv_scale)
        return self

    def lathe(self, profile, segments, uv=(1.0, 1.0), center=(0, 0, 0)):
        """Revolve (radius, y) points, bottom to top, around the Y axis."""
        p = np.asarray(profile, float)
        c = np.asarray(center, float)
        base, rows = len(self.pos), len(p)
        for r in range(rows):
            t = p[min(r + 1, rows - 1)] - p[max(r - 1, 0)]
            for s in range(segments + 1):
                a = 2 * math.pi * s / segments
                ca, sa = math.cos(a), math.sin(a)
                n = np.array([t[1] * ca, -t[0], t[1] * sa])
                self.nrm.append(n / (np.linalg.norm(n) or 1.0))
                self.pos.append(c + [p[r][0] * ca, p[r][1], p[r][0] * sa])
                self.uv.append((s / segments * uv[0], r / (rows - 1) * uv[1]))
        for r in range(rows - 1):
            for s in range(segments):
                a = base + r * (segments + 1) + s
                b, d, e = a + 1, a + segments + 1, a + segments + 2
                if p[r][0] > 1e-6:
                    self.idx += [a, d, b]
                if p[r + 1][0] > 1e-6:
                    self.idx += [b, d, e]
        return self

    def sphere(self, radius, segments, rings, center=(0, 0, 0)):
        prof = [(radius * math.sin(math.pi * i / rings), -radius * math.cos(math.pi * i / rings))
                for i in range(rings + 1)]
        prof[0], prof[-1] = (0.0, -radius), (0.0, radius)
        return self.lathe(prof, segments, center=center)

    def terrain(self, size, div, height, uv_scale=0.25):
        base = len(self.pos)
        step = size / div
        for j in range(div + 1):
            for i in range(div + 1):
                x, z = i * step - size / 2, j * step - size / 2
                e = 0.1
                n = np.array([height(x - e, z) - height(x + e, z), 2 * e,
                              height(x, z - e) - height(x, z + e)])
                self.pos.append(np.array([x, height(x, z), z]))
                self.nrm.append(n / np.linalg.norm(n))
                self.uv.append((x * uv_scale, z * uv_scale))
        for j in range(div):
            for i in range(div):
                a = base + j * (div + 1) + i
                b, c, d = a + 1, a + div + 2, a + div + 1
                self.idx += [a, c, b, a, d, c]
        return self

    def compact(self):
        """Drop vertices no triangle uses."""
        used = sorted(set(self.idx))
        remap = {old: new for new, old in enumerate(used)}
        self.pos, self.nrm, self.uv = ([a[i] for i in used] for a in (self.pos, self.nrm, self.uv))
        self.idx = [remap[i] for i in self.idx]
        return self

    @property
    def triangles(self):
        return len(self.idx) // 3


def _floats(values):
    return " ".join(f"{v:.6g}" for v in np.asarray(values, float).ravel())


def _source(sid, values, params):
    stride = len(params)
    count = len(values)
    p = "".join(f'<param name="{n}" type="float"/>' for n in params)
    return (f'<source id="{sid}"><float_array id="{sid}-array" count="{count * stride}">'
            f'{_floats(values)}</float_array><technique_common><accessor source="#{sid}-array" '
            f'count="{count}" stride="{stride}">{p}</accessor></technique_common></source>')


def _header():
    return ('<?xml version="1.0" encoding="utf-8"?>\n'
            '<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">'
            '<asset><contributor><authoring_tool>kvgpu test scenes</authoring_tool></contributor>'
            '<unit meter="1" name="meter"/><up_axis>Y_UP</up_axis></asset>')


def _materials(names):
    images = "".join(f'<image id="{m}-img" name="{m}-img"><init_from>{m}.dds</init_from></image>' for m in names)
    mats = "".join(f'<material id="{m}-mat" name="{m}"><instance_effect url="#{m}-fx"/></material>' for m in names)
    fx = "".join(
        f'<effect id="{m}-fx"><profile_COMMON>'
        f'<newparam sid="{m}-surface"><surface type="2D"><init_from>{m}-img</init_from></surface></newparam>'
        f'<newparam sid="{m}-sampler"><sampler2D><source>{m}-surface</source></sampler2D></newparam>'
        f'<technique sid="common"><phong><diffuse><texture texture="{m}-sampler" texcoord="CHANNEL0"/>'
        f'</diffuse></phong></technique></profile_COMMON></effect>' for m in names)
    return (f"<library_images>{images}</library_images><library_materials>{mats}</library_materials>"
            f"<library_effects>{fx}</library_effects>")


def _geometry(name, mesh, material):
    g = f"{name}-geo"
    tri = np.repeat(np.asarray(mesh.idx), 3)
    return (f'<geometry id="{g}" name="{name}"><mesh>'
            + _source(f"{g}-pos", mesh.pos, "XYZ") + _source(f"{g}-nrm", mesh.nrm, "XYZ")
            + _source(f"{g}-uv", mesh.uv, "ST")
            + f'<vertices id="{g}-vtx"><input semantic="POSITION" source="#{g}-pos"/></vertices>'
            f'<triangles count="{mesh.triangles}" material="{material}">'
            f'<input semantic="VERTEX" offset="0" source="#{g}-vtx"/>'
            f'<input semantic="NORMAL" offset="1" source="#{g}-nrm"/>'
            f'<input semantic="TEXCOORD" offset="2" set="0" source="#{g}-uv"/>'
            f'<p>{" ".join(map(str, tri))}</p></triangles></mesh></geometry>')


def _bind(material):
    return (f'<bind_material><technique_common><instance_material symbol="{material}" '
            f'target="#{material}-mat"/></technique_common></bind_material>')


_SCENE_EXTRA = ('<extra><technique profile="FCOLLADA"><start_time>{0}</start_time>'
                '<end_time>{1}</end_time></technique></extra>')


def write_dae(path, parts):
    """parts: list of (name, Mesh, material name)."""
    names = sorted({m for _, _, m in parts})
    for _, mesh, _ in parts:
        mesh.compact()
    nodes = "".join(
        f'<node id="{n}" name="{n}" type="NODE"><instance_geometry url="#{n}-geo">{_bind(m)}'
        f'</instance_geometry></node>' for n, _, m in parts)
    geo = "".join(_geometry(n, g, m) for n, g, m in parts)
    path.write_text(_header() + _materials(names) + f"<library_geometries>{geo}</library_geometries>"
                    f'<library_visual_scenes><visual_scene id="s" name="s">{nodes}'
                    + _SCENE_EXTRA.format(0, 0)
                    + '</visual_scene></library_visual_scenes><scene><instance_visual_scene url="#s"/></scene></COLLADA>\n')
    return sum(g.triangles for _, g, _ in parts)


def write_skinned_dae(path, anim_path, name, mesh, material, bones, seconds, sway):
    """A chain of `bones` joints along +Y; sway(bone, t) gives degrees around Z."""
    mesh.compact()
    height = max(p[1] for p in mesh.pos)
    seg = height / bones
    joints = [f"bone{i}" for i in range(bones)]
    inv = []
    for i in range(bones):
        m = np.eye(4)
        m[1, 3] = -i * seg
        inv.append(m)
    weights, vcount, v = [], [], []
    for p in mesh.pos:
        f = min(max(p[1] / seg - 0.5, 0.0), bones - 1.0)
        a = int(f)
        b, w = min(a + 1, bones - 1), f - a
        pairs = [(a, 1 - w)] + ([(b, w)] if w > 1e-3 and b != a else [])
        total = sum(x for _, x in pairs)
        vcount.append(len(pairs))
        for bone, weight in pairs:
            v += [bone, len(weights)]
            weights.append((weight / total,))
    g, c = f"{name}-geo", f"{name}-skin"
    skin = (f'<controller id="{c}"><skin source="#{g}"><bind_shape_matrix>{_floats(np.eye(4))}</bind_shape_matrix>'
            f'<source id="{c}-joints"><Name_array id="{c}-joints-array" count="{bones}">{" ".join(joints)}</Name_array>'
            f'<technique_common><accessor source="#{c}-joints-array" count="{bones}" stride="1">'
            f'<param name="JOINT" type="Name"/></accessor></technique_common></source>'
            f'<source id="{c}-inv"><float_array id="{c}-inv-array" count="{bones * 16}">{_floats(inv)}</float_array>'
            f'<technique_common><accessor source="#{c}-inv-array" count="{bones}" stride="16">'
            f'<param name="TRANSFORM" type="float4x4"/></accessor></technique_common></source>'
            + _source(f"{c}-w", weights, ["WEIGHT"])
            + f'<joints><input semantic="JOINT" source="#{c}-joints"/>'
            f'<input semantic="INV_BIND_MATRIX" source="#{c}-inv"/></joints>'
            f'<vertex_weights count="{len(vcount)}"><input semantic="JOINT" offset="0" source="#{c}-joints"/>'
            f'<input semantic="WEIGHT" offset="1" source="#{c}-w"/><vcount>{" ".join(map(str, vcount))}</vcount>'
            f'<v>{" ".join(map(str, v))}</v></vertex_weights></skin></controller>')
    chain, tail = "", ""
    for i, j in enumerate(joints):
        chain += (f'<node id="{j}" name="{j}" sid="{j}" type="JOINT"><translate sid="translate">0 {seg if i else 0:.6g} 0'
                  f'</translate><rotate sid="rotateZ">0 0 1 0</rotate><rotate sid="rotateY">0 1 0 0</rotate>'
                  f'<rotate sid="rotateX">1 0 0 0</rotate>')
        tail += "</node>"
    skeleton = chain + tail
    scene_head = '<library_visual_scenes><visual_scene id="s" name="s">'
    scene_tail = ('</visual_scene></library_visual_scenes><scene><instance_visual_scene url="#s"/></scene></COLLADA>\n')
    path.write_text(_header() + _materials([material])
                    + f"<library_geometries>{_geometry(name, mesh, material)}</library_geometries>"
                    f"<library_controllers>{skin}</library_controllers>" + scene_head + skeleton
                    + f'<node id="{name}" name="{name}" type="NODE"><instance_controller url="#{c}">'
                    f'<skeleton>#{joints[0]}</skeleton>{_bind(material)}</instance_controller></node>'
                    + _SCENE_EXTRA.format(0, seconds) + scene_tail)
    times = np.linspace(0, seconds, 16)
    anims = ""
    for i, j in enumerate(joints):
        a = f"{j}-anim"
        values = [(sway(i, t),) for t in times]
        interp = " ".join(["LINEAR"] * len(times))
        anims += (f'<animation id="{a}">' + _source(f"{a}-in", [(t,) for t in times], ["TIME"])
                  + _source(f"{a}-out", values, ["ANGLE"])
                  + f'<source id="{a}-interp"><Name_array id="{a}-interp-array" count="{len(times)}">{interp}</Name_array>'
                  f'<technique_common><accessor source="#{a}-interp-array" count="{len(times)}" stride="1">'
                  f'<param name="INTERPOLATION" type="Name"/></accessor></technique_common></source>'
                  f'<sampler id="{a}-smp"><input semantic="INPUT" source="#{a}-in"/>'
                  f'<input semantic="OUTPUT" source="#{a}-out"/>'
                  f'<input semantic="INTERPOLATION" source="#{a}-interp"/></sampler>'
                  f'<channel source="#{a}-smp" target="{j}/rotateZ.ANGLE"/></animation>')
    anim_path.write_text(_header() + f"<library_animations>{anims}</library_animations>" + scene_head + skeleton
                         + _SCENE_EXTRA.format(0, seconds) + scene_tail)
    return mesh.triangles

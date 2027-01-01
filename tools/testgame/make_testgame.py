#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Generate a complete, original game root for engine tests.

Everything is made here: textures, meshes, materials, maps, language file and
font. Nothing comes from a commercial game. The output is a build product; it
does not belong in the repository.

usage: make_testgame.py OUTPUT_DIRECTORY [GAME]
  GAME  amnesia-the-dark-descent (default) or amnesia-a-machine-for-pigs
"""
import json
import math
import re
import sys
from pathlib import Path
from xml.sax.saxutils import escape, quoteattr

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import textures as tx  # noqa: E402
from meshes import Mesh, write_dae, write_skinned_dae  # noqa: E402

SEED = 20261229
DESCENT, PIGS = "amnesia-the-dark-descent", "amnesia-a-machine-for-pigs"


def attrs(**kw):
    def text(v):
        if isinstance(v, bool):
            return "true" if v else "false"
        if isinstance(v, (tuple, list, np.ndarray)):
            return " ".join(f"{x:.6g}" for x in v)
        return f"{v:.6g}" if isinstance(v, float) else str(v)
    return " ".join(f'{k}="{text(v)}"' for k, v in kw.items())


class Map:
    """Writes the engine's .map XML."""

    def __init__(self, name, **data):
        self.name, self.data, self.next_id = name, data, 1
        self.meshes, self.entity_files, self.decal_files = [], [], []
        self.static, self.planes, self.decals, self.entities = [], [], [], []
        self.on_enter = ""

    def _id(self):
        self.next_id += 1
        return self.next_id

    @staticmethod
    def _index(table, item):
        if item not in table:
            table.append(item)
        return table.index(item)

    def mesh(self, model, pos, rot=(0, 0, 0), scale=(1, 1, 1), collides=True):
        i, n = self._index(self.meshes, f"models/{model}.dae"), self._id()
        self.static.append("<StaticObject " + attrs(
            ID=n, Name=f"static_{n}", FileIndex=i, WorldPos=pos, Rotation=rot, Scale=scale,
            Collides=collides, CastShadows=True) + "/>")

    def plane(self, material, start, end, tile, down=False):
        """Horizontal plane between two corners; `down` makes it a ceiling.

        The engine builds a plane facing up with its smallest corner at the
        origin, so the position is that corner and a ceiling is turned over.
        """
        n = self._id()
        w, d = end[0] - start[0], end[2] - start[2]
        pos = (start[0], start[1], end[2]) if down else start
        self.planes.append("<Plane " + attrs(
            ID=n, Name=f"plane_{n}", Material=f"materials/{material}.mat", WorldPos=pos,
            Rotation=(math.pi if down else 0, 0, 0), Scale=(1, 1, 1), StartCorner=start, EndCorner=end,
            Corner1UV=(0, d / tile), Corner2UV=(0, 0), Corner3UV=(w / tile, 0), Corner4UV=(w / tile, d / tile),
            Collides=True, CastShadows=True) + "/>")

    def decal(self, material, center, normal, size, spin=0.0, color=(1, 1, 1, 1)):
        i, n = self._index(self.decal_files, f"materials/{material}.mat"), self._id()
        nv = np.asarray(normal, float)
        up = np.array([0, 0, 1.0]) if abs(nv[1]) > 0.9 else np.array([0, 1.0, 0])
        r = np.cross(up, nv)
        r /= np.linalg.norm(r)
        u = np.cross(nv, r)
        r, u = r * math.cos(spin) + u * math.sin(spin), u * math.cos(spin) - r * math.sin(spin)
        c = np.asarray(center, float) + nv * 0.01
        h = size / 2
        p = [c - r * h - u * h, c + r * h - u * h, c + r * h + u * h, c - r * h + u * h]
        flat = lambda a: " ".join(f"{x:.5g}" for x in np.asarray(a, float).ravel())  # noqa: E731
        self.decals.append("<Decal " + attrs(ID=n, Name=f"decal_{n}", MaterialIndex=i, Color=color)
                           + '><DecalMesh NumVerts="4" NumInds="6">'
                           f'<Positions Array="{flat([[*v, 1] for v in p])}"/><Normals Array="{flat([nv] * 4)}"/>'
                           '<TexCoords Array="0 1 0 1 1 0 1 0 0 0 0 0"/>'
                           f'<Tangents Array="{flat([list(r) + [1]] * 4)}"/>'
                           '<Indices Array="0 1 2 0 2 3"/></DecalMesh></Decal>')

    def _entity(self, tag, pos, rot=(0, 0, 0), scale=(1, 1, 1), name=None, variables=None, **kw):
        n = self._id()
        inner = "".join("<Var " + attrs(ObjectId=n, Name=k, Value=v) + "/>" for k, v in (variables or {}).items())
        self.entities.append(f"<{tag} " + attrs(
            ID=n, Name=name or f"{tag}_{n}", Active=True, WorldPos=pos, Rotation=rot, Scale=scale, **kw)
            + (f"><UserVariables>{inner}</UserVariables></{tag}>" if variables else "/>"))
        return name or f"{tag}_{n}"

    def entity(self, file, pos, rot=(0, 0, 0)):
        self._entity("Entity", pos, rot, FileIndex=self._index(self.entity_files, f"entities/{file}.ent"))

    def area(self, kind, pos, name, rot=(0, 0, 0), **kw):
        self._entity("Area", pos, rot, name=name, AreaType=kind, **kw)

    def point_light(self, pos, color, radius, flicker=False, **more):
        extra = dict(FlickerActive=True, FlickerOnMinLength=0.1, FlickerOnMaxLength=0.6, FlickerOffMinLength=0.05,
                     FlickerOffMaxLength=0.2, FlickerOffColor=[c * 0.6 for c in color], FlickerOffRadius=radius * 0.8,
                     FlickerFade=True, FlickerOnFadeLength=0.1, FlickerOffFadeLength=0.1) if flicker else {}
        return self._entity("PointLight", pos, DiffuseColor=color, Radius=float(radius), CastShadows=False, **extra, **more)

    def spot_light(self, pos, rot, color, radius, fov=1.0, gobo=""):
        return self._entity("SpotLight", pos, rot, DiffuseColor=color, Radius=float(radius), FOV=fov, Aspect=1.0,
                            NearClipPlane=0.1, CastShadows=True, Gobo=gobo)

    def box_light(self, pos, size, color):
        self._entity("BoxLight", pos, scale=size, Size=size, DiffuseColor=color, BlendFunc=1)

    def billboard(self, material, pos, size, color, light=""):
        self._entity("Billboard", pos, MaterialFile=f"materials/{material}.mat", BillboardType="Point",
                     BillboardSize=(size, size), BillboardOffset=0.05, BillboardColor=color, IsHalo=False,
                     ConnectLight=light)

    def particles(self, file, pos):
        self._entity("ParticleSystem", pos, File=f"particles/{file}.ps", Color=(1, 1, 1, 1), FadeAtDistance=False,
                     MinFadeDistanceStart=1.0, MinFadeDistanceEnd=0.0, MaxFadeDistanceStart=100.0,
                     MaxFadeDistanceEnd=110.0)

    def fog(self, pos, size, color, start, end):
        self._entity("FogArea", pos, scale=size, Size=size, Color=color, Start=float(start), End=float(end),
                     FalloffExp=1.0, ShownBacksideWhenInside=True, ShownBacksideWhenOutside=True)

    def start(self, pos, yaw=0.0, name="PlayerStartArea_1"):
        self.area("PlayerStart", pos, name, (0, yaw, 0))

    def path_nodes(self, points):
        for i, p in enumerate(points):
            self.area("PathNode", p, f"PathNodeArea_{i + 1:03d}")

    def write(self, root):
        def index(tag, files):
            items = "".join(f'<File Id="{i}" Path="{f}"/>' for i, f in enumerate(files))
            return f'<{tag} NumOfFiles="{len(files)}">{items}</{tag}>'
        data = dict(Name=self.name, FogActive=False, SkyBoxActive=False)
        data.update(self.data)
        (root / "maps" / f"{self.name}.map").write_text(
            '<?xml version="1.0" encoding="UTF-8"?>\n<Level><MapData ' + attrs(**data) + "><MapContents>"
            + index("FileIndex_StaticObjects", self.meshes) + index("FileIndex_Entities", self.entity_files)
            + index("FileIndex_Decals", self.decal_files)
            + "\n<StaticObjects>" + "\n".join(self.static) + "</StaticObjects>"
            + "\n<Primitives>" + "\n".join(self.planes) + "</Primitives>"
            + "\n<Decals>" + "\n".join(self.decals) + "</Decals>"
            + "\n<Entities>" + "\n".join(self.entities) + "</Entities></MapContents></MapData></Level>\n")
        (root / "maps" / f"{self.name}.hps").write_text(
            f"void OnStart()\n{{\n}}\n\nvoid OnEnter()\n{{\n{self.on_enter}}}\n\nvoid OnLeave()\n{{\n}}\n")


# ---------------------------------------------------------------- materials

def material(root, name, kind="SolidDiffuse", physics="stone", blend="Add", wrap="Repeat", variables=None,
             uv_anim="", compress=False, **units):
    slots = "".join(f'<{slot} File="{file}" Type="{"Cube" if slot == "CubeMap" else "2D"}" MipMaps="true" '
                    f'Compress="{str(compress).lower()}" Wrap="{wrap}"/>' for slot, file in units.items())
    var = "".join(f'<Var Name="{k}" Value="{v}"/>' for k, v in (variables or {}).items())
    (root / "materials" / f"{name}.mat").write_text(
        f'<Material><Main Type="{kind}" BlendMode="{blend}" PhysicsMaterial="{physics}" DepthTest="true" Value="1"/>'
        f"<TextureUnits>{slots}</TextureUnits><UvAnimations>{uv_anim}</UvAnimations>"
        f"<SpecificVariables>{var}</SpecificVariables></Material>\n")


def make_materials(root, rng):
    t = root / "textures"
    n = lambda s, c, o=4: tx.noise(s, c, rng, o)  # noqa: E731
    solid = {
        "wall": tx.tint(tx.bricks(512, rng), (28, 22, 20), (176, 140, 118)),
        "floor": tx.tint(tx.planks(512, rng), (30, 18, 10), (150, 104, 62)),
        "ceiling": tx.tint(n(256, 4), (60, 58, 54), (120, 116, 108)),
        "stone": tx.tint(n(512, 8), (46, 48, 52), (150, 152, 156)),
        "metal": tx.tint(n(256, 32, 2), (70, 74, 82), (150, 156, 168)),
        "wood": tx.tint(tx.planks(256, rng, 3), (48, 26, 12), (168, 112, 60)),
        "ground": tx.tint(n(512, 8), (32, 44, 20), (110, 122, 62)),
        "skin": tx.tint(n(256, 8), (90, 60, 50), (190, 150, 130)),
    }
    for name, img in solid.items():
        tx.write_dds(t / f"{name}.dds", img)
        material(root, name, physics="wood" if name in ("floor", "wood") else "stone", Diffuse=f"{name}.dds")
    # Alpha-tested, dissolving and self-lit surfaces.
    y, x = np.mgrid[0:256, 0:256] / 256
    bars = ((x * 8) % 1 < 0.25) | ((y * 8) % 1 < 0.25)
    tx.write_dds(t / "grate.dds", tx.tint(n(256, 16), (50, 50, 54), (130, 130, 138), bars), b"DXT5")
    material(root, "grate", physics="metal", Diffuse="grate.dds", Alpha="grate.dds")
    material(root, "dissolve", variables={"AlphaDissolveFilter": "true"}, Diffuse="grate.dds", Alpha="grate.dds")
    tx.write_dds(t / "lamp.dds", tx.tint(n(128, 4), (120, 90, 40), (255, 220, 150)))
    tx.write_dds(t / "lamp_illum.dds", tx.tint(tx.radial(128, 0.5), (0, 0, 0), (255, 214, 140)))
    material(root, "lamp", physics="glass", Diffuse="lamp.dds", Illumination="lamp_illum.dds")
    # Inputs of the full screen effects, under the names the engine asks for.
    for i in range(3):
        tx.write_dds(t / f"posteffect_insanity_ampmap{i}.dds", tx.tint(n(128, 4, 2), (0, 40, 0), (255, 230, 255)))
    center = np.hypot(x - 0.5, y - 0.5)
    pull = np.stack([1 - x, 1 - y, np.clip(1 - 2 * center, 0, 1), np.ones_like(x)], -1)
    tx.write_dds(t / "posteffect_insanity_zoom.dds", (pull * 255).astype(np.uint8))
    tx.write_dds(t / "colorconv_sepia.dds", np.dstack([x[:4] ** e * 255 for e in (0.7, 0.9, 1.2)] + [x[:4] * 0 + 255]).astype(np.uint8))
    # Every translucent blend mode.
    window = np.where((x % 0.5 < 0.04) | (y % 0.5 < 0.04), 0.9, 0.35 + 0.15 * n(256, 4))
    glass = tx.tint(n(256, 4), (70, 110, 120), (170, 220, 230), window)
    tx.write_dds(t / "glass.dds", glass, b"DXT5")
    premul = glass.copy()
    premul[..., :3] = (glass[..., :3].astype(int) * glass[..., 3:] // 255).astype(np.uint8)
    tx.write_dds(t / "glass_premul.dds", premul, b"DXT5")
    tx.write_dds(t / "mulx2.dds", tx.tint(n(256, 8), (70, 70, 70), (190, 180, 160)))
    for mode, file in (("Add", "glass.dds"), ("Mul", "glass.dds"), ("MulX2", "mulx2.dds"), ("Alpha", "glass.dds"),
                       ("PremulAlpha", "glass_premul.dds")):
        material(root, f"trans_{mode.lower()}", "Translucent", "glass", mode, Diffuse=file)
    glow = tx.tint(tx.radial(128, 1.6), (0, 0, 0), (255, 226, 170), tx.radial(128, 1.6))
    tx.write_dds(t / "glow.dds", glow, b"DXT5")
    material(root, "glow", "Translucent", blend="Add", wrap="ClampToEdge", Diffuse="glow.dds")
    smoke = tx.tint(n(128, 4), (110, 110, 116), (190, 190, 196), tx.radial(128, 0.8) * n(128, 4))
    tx.write_dds(t / "smoke.dds", smoke, b"DXT5")
    material(root, "smoke", "Translucent", blend="Alpha", wrap="ClampToEdge", Diffuse="smoke.dds")
    # Decals.
    stain = tx.radial(256, 0.5) * (n(256, 6) > 0.45)
    tx.write_dds(t / "stain.dds", tx.tint(n(256, 8), (40, 16, 10), (96, 40, 26), stain), b"DXT5")
    tx.write_dds(t / "crack.dds", tx.tint(1 - tx.radial(256, 0.5) * (np.abs(n(256, 5) - 0.5) < 0.03), (30, 30, 30),
                                          (255, 255, 255)))
    material(root, "decal_alpha", "Decal", blend="Alpha", wrap="ClampToEdge", Diffuse="stain.dds")
    material(root, "decal_mul", "Decal", blend="Mul", wrap="ClampToEdge", Diffuse="crack.dds")
    # Sky: a gradient with noise clouds, seamless because it is a function of direction.
    s = 256
    v, u = (np.mgrid[0:s, 0:s] + 0.5) / s * 2 - 1
    one = np.ones_like(u)
    dirs = [(one, -v, -u), (-one, -v, u), (u, one, v), (u, -one, -v), (u, -v, one), (-u, -v, -one)]
    faces = []
    for d in dirs:
        dx, dy, dz = (c / np.sqrt(d[0] ** 2 + d[1] ** 2 + d[2] ** 2) for c in d)
        cloud = np.clip(np.sin(dx * 9 + 2 * np.sin(dz * 7)) * np.sin(dz * 8 + dy * 5) - 0.2, 0, 1) * np.clip(dy * 3, 0, 1)
        g = np.clip(dy * 0.9 + 0.2, 0, 1)[..., None]
        rgb = (1 - g) * np.array([176, 150, 130]) + g * np.array([40, 66, 120]) + cloud[..., None] * 90
        faces.append(np.dstack([np.clip(rgb, 0, 255), np.full((s, s), 255.0)]).astype(np.uint8))
    tx.write_dds(t / "sky.dds", faces)
    # Names the engine itself asks for.
    core = root / "core" / "textures"
    tx.write_image(core / "core_dissolve.tga", tx.tint(rng.random((128, 128)), (0, 0, 0), (255, 255, 255)))
    ramp = np.linspace(1, 0, 256)[None, :].repeat(4, 0)
    tx.write_image(core / "core_falloff_linear.tga", tx.tint(ramp, (0, 0, 0), (255, 255, 255)))
    tx.write_dds(core / "core_shape.dds", tx.tint(n(64, 8), (90, 90, 90), (200, 200, 200)))
    material(root, "core_shape", Diffuse="core_shape.dds")
    (root / "materials" / "core_shape.mat").rename(root / "core" / "models" / "core_shape.mat")
    material(root, "fastload_material", Diffuse="stone.dds")


# ------------------------------------------------------------------- models

def make_models(root):
    m = root / "models"
    tris = {}
    core = root / "core" / "models"
    write_dae(core / "core_box.dae", [("box", Mesh().box((1, 1, 1)), "core_shape")])
    pyramid = Mesh().lathe([(0.0, 0.0), (2 ** 0.5 / 2, 1.0), (0.0, 1.0)], 4)
    write_dae(core / "core_pyramid.dae", [("pyramid", pyramid, "core_shape")])
    for n in (5, 7, 12):
        write_dae(core / f"core_{n}_{n}_sphere.dae", [("sphere", Mesh().sphere(1.0, n, n), "core_shape")])

    pillar = [(0.5, 0.0), (0.5, 0.2), (0.32, 0.3), (0.28, 1.5), (0.32, 2.7), (0.5, 2.8), (0.5, 3.0)]
    vase = [(0.0, 0.0), (0.14, 0.0), (0.2, 0.12), (0.24, 0.3), (0.18, 0.5), (0.09, 0.6), (0.12, 0.7)]
    models = {
        "wall": [("wall", Mesh().box((4, 3, 0.2), (0, 1.5, 0), 6, 0.5), "wall")],
        "arch": [("sides", Mesh().box((1.2, 3, 0.2), (-1.4, 1.5, 0), 4, 0.5).box((1.2, 3, 0.2), (1.4, 1.5, 0), 4, 0.5)
                  .box((1.6, 0.7, 0.2), (0, 2.65, 0), 3, 0.5), "wall")],
        "pillar": [("pillar", Mesh().lathe(pillar, 24, (2, 3)), "stone")],
        "vase": [("vase", Mesh().lathe(vase, 32, (2, 1)), "metal")],
        "table": [("top", Mesh().box((1.6, 0.08, 0.9), (0, 0.8, 0), 4), "wood"),
                  ("legs", Mesh().box((0.08, 0.76, 0.08), (-0.7, 0.38, -0.35)).box((0.08, 0.76, 0.08), (0.7, 0.38, -0.35))
                   .box((0.08, 0.76, 0.08), (-0.7, 0.38, 0.35)).box((0.08, 0.76, 0.08), (0.7, 0.38, 0.35)), "wood")],
        "shelf": [("shelf", _shelf(), "wood")],
        "rock": [("rock", _rock(), "stone")],
        "pane": [("pane", Mesh().grid((-1, 0, 0), (2, 0, 0), (0, 2, 0), 2, 2, 0.5), "trans_alpha")],
        "grate": [("grate", Mesh().grid((-1, 0, 0), (2, 0, 0), (0, 2, 0), 1, 1, 0.5)
                   .grid((1, 0, 0), (-2, 0, 0), (0, 2, 0), 1, 1, 0.5), "grate")],
        "dissolve": [("dissolve", Mesh().sphere(0.5, 24, 16, (0, 0.8, 0)), "dissolve")],
        "terrain": [("terrain", Mesh().terrain(80, 80, _hill), "ground")],
        "lampbulb": [("bulb", Mesh().sphere(0.15, 16, 10), "lamp")],
    }
    for mode in ("add", "mul", "mulx2", "premulalpha"):
        models[f"pane_{mode}"] = [("pane", Mesh().grid((-1, 0, 0), (2, 0, 0), (0, 2, 0), 2, 2, 0.5), f"trans_{mode}")]
    for name, parts in models.items():
        tris[name] = write_dae(m / f"{name}.dae", parts)

    # Physics props.
    _prop(root, "crate", [("crate", Mesh().box((0.6, 0.6, 0.6), div=2, uv_scale=1.6), "wood")], "Box", (0.6, 0.6, 0.6), 20)
    _prop(root, "ball", [("ball", Mesh().sphere(0.3, 24, 16), "metal")], "Sphere", (0.3, 0.3, 0.3), 8)
    # A swaying column with a skeleton: CPU skinning load.
    body = Mesh().lathe([(0.32 - 0.24 * i / 48 + 0.05 * math.sin(i * 0.9), 2.0 * i / 48) for i in range(48)] + [(0, 2.0)],
                        32, (2, 4))
    tris["worm"] = write_skinned_dae(root / "entities" / "worm.dae", root / "entities" / "worm_sway.dae_anim", "worm",
                                     body, "skin", 16, 2.0,
                                     lambda b, s: 9.0 * math.sin(math.tau * s / 2.0 + b * 0.45))
    _skinned_entity(root / "entities" / "worm.ent", "worm", "worm_sway", 16)
    # The engine always creates the player's hands.
    hands = root / "models" / "player" / "hands"
    hands.mkdir(parents=True, exist_ok=True)
    arm = Mesh().lathe([(0.03, 0.0), (0.03, 0.2), (0.0, 0.2)], 8)
    write_skinned_dae(hands / "hands.dae", hands / "hands_idle.dae_anim", "hands", arm, "skin", 2, 1.0,
                      lambda b, s: 2.0 * math.sin(math.tau * s))
    _skinned_entity(hands / "hands.ent", "hands", "hands_idle", 2, "PlayerHands")
    return tris


def _skinned_entity(path, name, animation, bones, kind="Object"):
    # The engine turns every scene node of a skinned file into a bone, the mesh node included.
    bone_names = [f"bone{i}" for i in range(bones)] + [name]
    bone_list = "".join(f'<Bone ID="{100 + i}" Name="{b}"/>' for i, b in enumerate(bone_names))
    path.write_text(
        f'<Entity><ModelData><Mesh Filename="{name}.dae"><SubMesh ID="1" Name="{name}" Material="" Static="false" '
        'WorldPos="0 0 0" Rotation="0 0 0" Scale="1 1 1"/></Mesh><Animations>'
        f'<Animation File="{animation}.dae_anim" Name="Idle" Speed="1" SpecialEventTime="0"/></Animations>'
        f"<Entities/><Bones>{bone_list}</Bones><Shapes/><Bodies/><Joints/></ModelData>"
        f'<UserDefinedVariables EntityType="{kind}" EntitySubType="Static">'
        '<Var Name="PlayAnimationAtStart" Value="true"/></UserDefinedVariables></Entity>\n')


def _shelf():
    s = Mesh().box((0.06, 2, 0.35), (-0.7, 1, 0)).box((0.06, 2, 0.35), (0.7, 1, 0)).box((1.4, 2, 0.03), (0, 1, -0.16), 3)
    for i in range(5):
        s.box((1.34, 0.04, 0.32), (0, 0.1 + 0.45 * i, 0), 2)
        for b in range(9 if i < 4 else 0):
            h = 0.24 + 0.03 * ((b * 7 + i * 3) % 5)
            s.box((0.07, h, 0.22), (-0.55 + b * 0.13, 0.12 + 0.45 * i + h / 2, 0.02))
    return s


def _rock():
    r = Mesh().sphere(0.6, 24, 16)
    r.pos = [p * (1 + 0.22 * math.sin(5 * p[0] + 3 * p[2]) * math.cos(4 * p[1] + 2 * p[0])) for p in r.pos]
    return r


def _hill(x, z):
    d = math.hypot(x, z)
    return 0.0 if d < 6 else (1 - math.exp(-(d - 6) / 12)) * (1.6 * math.sin(x * 0.18) * math.cos(z * 0.21) + d * 0.05)


def _prop(root, name, parts, shape, size, mass):
    write_dae(root / "entities" / f"{name}.dae", parts)
    sub = parts[0][0]
    (root / "entities" / f"{name}.ent").write_text(
        f'<Entity><ModelData><Mesh Filename="{name}.dae"><SubMesh ID="1" Name="{sub}" Material="" Static="false" '
        'WorldPos="0 0 0" Rotation="0 0 0" Scale="1 1 1"/></Mesh><Animations/><Entities/><Bones/>'
        f'<Shapes><Shape ID="2" ShapeType="{shape}" RelativeTranslation="0 0 0" RelativeRotation="0 0 0" '
        f'WorldPos="0 0 0" Rotation="0 0 0" Scale="{" ".join(map(str, size))}"/></Shapes>'
        f'<Bodies><Body ID="3" Name="Body" Material="wood" Mass="{mass}" AngularDamping="0.1" LinearDamping="0.1" '
        'WorldPos="0 0 0" Rotation="0 0 0" Scale="1 1 1" HasGravity="true" CollideCharacter="true" '
        'CollideNonCharacter="true" ContinuousCollision="false" MaxAngularSpeed="20" MaxLinearSpeed="20">'
        '<Children><Child ID="1"/></Children><Shape ID="2"/></Body></Bodies><Joints/></ModelData>'
        '<UserDefinedVariables EntityType="Object" EntitySubType="Grab"/></Entity>\n')


def make_particles(root):
    def emitter(**kw):
        base = dict(PEType="Normal", Respawn=True, StartPosType="Box", StartVelType="Box", GravityType="None",
                    CoordSystem="World", DeathType="Age", DrawType="Point", MaterialNum=1, AnimationLength=1,
                    SubDiv="1 1", SubDivType="Random", MinSpeedMultiply=1, MaxSpeedMultiply=1, MinVelMaximum=0,
                    MaxVelMaximum=0, StartRelSize=0.3, MiddleRelSize=1, MiddleRelSizeTime=0.5,
                    MiddleRelSizeLength=0.2, EndRelSize=1.2, StartRelColor="1 1 1 0", MiddleRelColor="1 1 1 1",
                    MiddleRelColorTime=0.3, MiddleRelColorLength=0.4, EndRelColor="1 1 1 0")
        base.update(kw)
        return "<ParticleEmitter " + attrs(**base) + "/>"
    files = {
        "smoke": [emitter(Name="smoke", Material="materials/smoke.mat", MaxParticleNum=60, ParticlesPerSecond=15,
                          WarmUpTime=3, MinStartPos="-0.3 0 -0.3", MaxStartPos="0.3 0.1 0.3", MinStartVel="-0.1 0.3 -0.1",
                          MaxStartVel="0.1 0.6 0.1", MinLifeSpan=3, MaxLifeSpan=4, MinStartSize="0.3 0.3",
                          MaxStartSize="0.6 0.6", MinStartColor="0.5 0.5 0.5 0.5", MaxStartColor="0.8 0.8 0.8 0.7",
                          UsePartSpin=True, PartSpinType="Constant", MinSpinRange=-0.5, MaxSpinRange=0.5)],
        "sparks": [emitter(Name="sparks", Material="materials/glow.mat", MaxParticleNum=80, ParticlesPerSecond=60,
                           WarmUpTime=1, MinStartPos="-0.05 0 -0.05", MaxStartPos="0.05 0 0.05", MinStartVel="-0.8 1.2 -0.8",
                           MaxStartVel="0.8 2.4 0.8", GravityType="Vector", GravityAcc="0 -4 0", MinLifeSpan=0.8,
                           MaxLifeSpan=1.3, MinStartSize="0.03 0.03", MaxStartSize="0.07 0.07",
                           MinStartColor="1 0.6 0.2 1", MaxStartColor="1 0.9 0.5 1")],
    }
    for name, emitters in files.items():
        (root / "particles" / f"{name}.ps").write_text("<ParticleSystem>" + "".join(emitters) + "</ParticleSystem>\n")


# --------------------------------------------------------------------- maps

WARM, COLD, GREEN = (1.0, 0.78, 0.5, 1.0), (0.45, 0.6, 1.0, 1.0), (0.5, 0.9, 0.55, 1.0)


def room(m, x, z, w, d, doors=()):
    """Room of 4 m wall segments with its min corner at (x, z)."""
    m.plane("floor", (x, 0, z), (x + 4 * w, 0, z + 4 * d), 2.0)
    m.plane("ceiling", (x, 3, z), (x + 4 * w, 3, z + 4 * d), 2.0, down=True)
    for i in range(w):
        m.mesh("arch" if ("n", i) in doors else "wall", (x + 4 * i + 2, 0, z))
        m.mesh("arch" if ("s", i) in doors else "wall", (x + 4 * i + 2, 0, z + 4 * d))
    for i in range(d):
        m.mesh("arch" if ("w", i) in doors else "wall", (x, 0, z + 4 * i + 2), (0, math.pi / 2, 0))
        m.mesh("arch" if ("e", i) in doors else "wall", (x + 4 * w, 0, z + 4 * i + 2), (0, math.pi / 2, 0))


def lamp(m, pos, color, radius, flicker=False):
    name = m.point_light(pos, color, radius, flicker)
    m.mesh("lampbulb", pos, collides=False)
    m.billboard("glow", pos, 0.8, color, name)


def make_maps(root, rng, game):
    maps = []

    m = Map("t01_room")
    room(m, -4, -4, 2, 2)
    lamp(m, (0, 2.4, 0), WARM, 8)
    m.mesh("table", (1.5, 0, 1.5))
    m.mesh("vase", (1.5, 0.84, 1.5))
    m.mesh("shelf", (-2, 0, -3.7))
    m.start((0, 0.05, 2.5))
    maps.append(m)

    m = Map("t02_rooms")
    for r in range(3):
        for c in range(3):
            doors = [("e", 0)] * (c < 2) + [("w", 0)] * (c > 0) + [("s", 1)] * (r < 2) + [("n", 1)] * (r > 0)
            x, z = c * 8, r * 8
            room(m, x, z, 2, 2, doors)
            lamp(m, (x + 4, 2.4, z + 4), (WARM, COLD, GREEN)[(r + c) % 3], 7, (r + c) % 2 == 1)
            m.mesh("pillar", (x + 1.2, 0, z + 6.6))
            m.mesh("pillar", (x + 6.8, 0, z + 1.4))
            m.mesh("shelf", (x + 6, 0, z + 0.45))
            m.mesh("table", (x + 5.4, 0, z + 5.6), (0, 0.4 * (r + c), 0))
            for k in range(4):
                p = rng.uniform(1, 7, 2)
                m.decal("decal_alpha" if k % 2 else "decal_mul", (x + p[0], 0, z + p[1]), (0, 1, 0),
                        rng.uniform(0.8, 2.0), rng.uniform(0, 6))
            m.decal("decal_mul", (x + 2, 1.6, z + 0.1), (0, 0, 1), 1.6)
    m.box_light((12, 1.5, 12), (24, 3, 24), (0.06, 0.06, 0.09, 1))
    m.start((4, 0.05, 6))
    m.path_nodes([(c * 8 + 4, 0, r * 8 + 3) for r in range(3) for c in range(3)])
    maps.append(m)

    m = Map("t03_translucent", FogActive=True, FogColor=(0.12, 0.13, 0.16, 1), FogStart=2.0, FogEnd=18.0,
            FogFalloffExp=1.0, FogCulling=True)
    room(m, -8, -6, 4, 3)
    lamp(m, (-4, 2.4, 0), WARM, 8)
    lamp(m, (4, 2.4, 0), COLD, 8)
    for i, p in enumerate(("pane_add", "pane_mul", "pane_mulx2", "pane", "pane_premulalpha", "grate", "dissolve")):
        m.mesh(p, (-6 + i * 2, 0.1, -2 + 0.4 * i), collides=False)
    m.particles("smoke", (-3, 0.1, 2))
    m.particles("sparks", (3, 0.8, 2))
    m.fog((5, 1, 3), (4, 2, 4), (0.3, 0.35, 0.3, 0.8), 0, 4)
    m.spot_light((0, 2.8, 4), (-0.9, 0, 0), (0.9, 0.9, 1.0, 1), 9, 1.1)
    m.start((0, 0.05, 4.5))
    m.path_nodes([(-6, 0, 4), (6, 0, 4), (0, 0, 1)])
    maps.append(m)

    m = Map("t04_outdoor", SkyBoxActive=True, SkyBoxTexture="sky.dds", SkyBoxColor=(1, 1, 1, 1), FogActive=True,
            FogColor=(0.5, 0.45, 0.42, 1), FogStart=20.0, FogEnd=70.0, FogFalloffExp=1.0, FogCulling=False)
    m.mesh("terrain", (0, 0, 0))
    for i in range(150):
        a, d = rng.uniform(0, math.tau), rng.uniform(7, 36)
        x, z = d * math.cos(a), d * math.sin(a)
        s = rng.uniform(0.5, 2.2)
        m.mesh("rock" if i % 3 else "pillar", (x, _hill(x, z) - 0.1, z), (0, rng.uniform(0, 6), 0), (s, s, s))
    m.box_light((0, 5, 0), (80, 30, 80), (0.35, 0.33, 0.36, 1))
    for i in range(6):
        a = math.tau * i / 6
        lamp(m, (5 * math.cos(a), 2.2, 5 * math.sin(a)), WARM if i % 2 else COLD, 7, i % 2 == 0)
    m.start((0, 0.1, 0))
    m.path_nodes([(5, 0, 0), (-5, 0, 0), (0, 0, 5)])
    maps.append(m)

    m = Map("t05_dynamic")
    room(m, -8, -8, 4, 4)
    lamp(m, (-4, 2.5, -4), WARM, 9)
    lamp(m, (4, 2.5, 4), COLD, 9)
    lamp(m, (4, 2.5, -4), GREEN, 9, True)
    for i in range(8):
        m.entity("worm", (-6 + 4 * (i % 4), 0, -6 + 5 * (i // 4)), (0, 0.7 * i, 0))
    for i in range(40):
        m.entity("crate" if i % 2 else "ball", (rng.uniform(-3, 3), 0.8 + 0.7 * (i // 8), rng.uniform(2, 6)))
    m.start((0, 0.05, 0))
    m.path_nodes([(-6, 0, 6), (6, 0, 6), (6, 0, -2)])
    maps.append(m)

    # Dense enough to stand in for a heavy level.
    m = Map("t06_stress", FogActive=True, FogColor=(0.05, 0.05, 0.07, 1), FogStart=6.0, FogEnd=40.0, FogCulling=True)
    w, d = 8, 8
    m.plane("floor", (0, 0, 0), (4 * w, 0, 4 * d), 2.0)
    m.plane("ceiling", (0, 3, 0), (4 * w, 3, 4 * d), 2.0, down=True)
    for i in range(w):
        m.mesh("wall", (4 * i + 2, 0, 0))
        m.mesh("wall", (4 * i + 2, 0, 4 * d))
        m.mesh("wall", (0, 0, 4 * i + 2), (0, math.pi / 2, 0))
        m.mesh("wall", (4 * w, 0, 4 * i + 2), (0, math.pi / 2, 0))
    for r in range(d):
        for c in range(w):
            x, z = 4 * c + 2, 4 * r + 2
            m.mesh("pillar", (x + 1.6, 0, z + 1.6))
            m.mesh(("shelf", "table", "rock", "shelf")[(r * 3 + c) % 4], (x, 0, z - 0.8), (0, (r + c) % 4 * math.pi / 2, 0))
            m.mesh("vase", (x + 0.8, 0, z + 0.4))
            if (r + c) % 2:
                m.mesh("arch", (x, 0, z + 2), (0, 0, 0))
                lamp(m, (x, 2.5, z), (WARM, COLD, GREEN, WARM)[c % 4], 6, c % 3 == 0)
            if (r * c) % 5 == 1:
                m.particles("sparks" if r % 2 else "smoke", (x - 1, 0.2, z + 1))
            m.decal("decal_alpha", (x - 0.8, 0, z + 0.8), (0, 1, 0), 1.5, r + c)
    for i in range(6):
        m.entity("worm", (6 + 4 * i, 0, 14), (0, i, 0))
    for i in range(20):
        m.entity("crate", (14 + rng.uniform(-1, 1), 0.5 + 0.7 * (i // 4), 18 + rng.uniform(-1, 1)))
    m.start((2, 0.05, 3.5))
    m.path_nodes([(x, 0, z) for z in (3.5, 15.5, 27.5) for x in (6, 14, 22, 30)])
    maps.append(m)

    # Every full screen effect at once.
    m = Map("t07_effects")
    room(m, -8, -8, 4, 4)
    lamp(m, (0, 2.4, 0), WARM, 10)
    lamp(m, (-5, 2.4, 5), COLD, 9)
    lamp(m, (5, 2.4, -5), GREEN, 9)
    for i in range(8):
        m.mesh("pillar", (5 * math.cos(i * math.tau / 8), 0, 5 * math.sin(i * math.tau / 8)))
    for i in range(3):
        m.entity("worm", (-3 + 3 * i, 0, -2), (0, i, 0))
    m.on_enter = ("\tFadeSepiaColorTo(0.6f, 100.0f);\n\tSetRadialBlurStartDist(0.1f);\n\tFadeRadialBlurTo(0.06f, 100.0f);\n"
                  "\tFadeImageTrailTo(0.5f, 100.0f);\n"
                  + ("\tSetPlayerSanity(10.0f);\n" if game == DESCENT else "\tSetPlayerInfection(60.0f);\n"))
    m.start((0, 0.05, 2.5))
    m.path_nodes([(-6, 0, 6), (6, 0, 6), (6, 0, -6)])
    maps.append(m)

    if game == PIGS:
        maps.append(make_grading_map(root))

    for m in maps:
        m.write(root)
    return [m.name for m in maps]


# Only what the game needs to start; zeros would divide by zero or stop the player.
PIGS_CONFIG = (
    '<Player_Infection NumberOfInfectionLevels="4" InfectionLevelOneSpeedMultiplier="1" InfectionLevelTwoSpeedMultiplier="1" '
    'InfectionLevelThreeSpeedMultiplier="0.9" InfectionLevelFourSpeedMultiplier="0.8" MaxInfectionLevelAtWhichPlayerCanRun="4" '
    'HighInfectionLimitForDeathTimer="101" StartSwayMinInfection="101" SwayMaxSavedPositions="2" InfectionVeryHighLimit="95"/>\n'
    '<Infection_ExtraEffects ImageTrailLevelOne="0.1" ImageTrailLevelTwo="0.3" ImageTrailLevelThree="0.5" ImageTrailLevelFour="0.6" '
    'RadialBlurLevelOne="0.01" RadialBlurLevelTwo="0.02" RadialBlurLevelThree="0.04" RadialBlurLevelFour="0.05" '
    'SepiaLevelOne="0.1" SepiaLevelTwo="0.2" SepiaLevelThree="0.3" SepiaLevelFour="0.4"/>\n')


def make_grading_map(root):
    """What only the later engine stores: brightness and falloff of lights, colour grading."""
    def grading(name, gain, gamma):
        n = 16
        blue, green, red = np.meshgrid(*[np.linspace(0, 1, n)] * 3, indexing="ij")
        cube = np.stack([red, green, blue], -1) ** np.array(gamma) * np.array(gain)
        rgba = np.full((n * n, n, 4), 255, np.uint8)
        rgba[..., :3] = np.rint(cube.reshape(n * n, n, 3) * 255)
        tx.write_image(root / "textures" / name, rgba)

    grading("colorgrading_base.png", (1, 1, 1), (1, 1, 1))
    grading("t08_grading_colorgrading.png", (1.0, 0.85, 0.6), (1.0, 1.1, 1.3))
    grading("cold.png", (0.6, 0.8, 1.0), (1.3, 1.1, 1.0))
    m = Map("t08_grading")
    room(m, -12, -4, 6, 2)
    # Equal static meshes become one object, and an object has one light: one model for each light.
    for i, (brightness, falloff, model) in enumerate(((1.0, 1.0, "pillar"), (2.0, 1.0, "table"), (1.0, 0.25, "shelf"), (1.0, 4.0, "rock"))):
        m.point_light((-9 + 6 * i, 2.4, 0), WARM if i % 2 else COLD, 6, i == 3, Brightness=brightness, Falloff=falloff)
        m.mesh(model, (-9 + 6 * i, 0, -2))
    m.area("ColorGrading", (9, 1, 0), "AreaColorGrading_1", scale=(6, 4, 8),
           variables=dict(LookUpTable="cold.png", FadeTime=1.0))
    m.start((-9, 0.05, 2))
    m.path_nodes([(-3, 0, 2), (3, 0, 2), (9, 0, 2)])
    return m


# ------------------------------------------------------------------- config

def make_config(root, game):
    c = root / "config"
    (c / "main_init.cfg").write_text(
        '<Directories MainSaveFolder="Main" BaseLanguageFolder="config/lang/" GameLanguageFolder="config/lang/" '
        'CustomStoryPath="custom_stories"/>\n'
        '<ConfigFiles Resources="resources.cfg" Materials="materials.cfg" Game="config/game.cfg" Menu="config/menu.cfg" '
        'PreMenu="config/pre_menu.cfg" Demo="config/demo.cfg" DefaultMainSettings="config/default_main_settings.cfg" '
        'DefaultMainSettingsSDL2="config/default_main_settings.cfg" DefaultUserSettings="config/default_user_settings.cfg" '
        'DefaultUserKeys="config/default_user_keys.cfg" DefaultUserKeysSDL2="config/default_user_keys.cfg" '
        'DefaultBaseLanguage="english.lang" DefaultGameLanguage="english.lang"/>\n'
        '<Variables GameName="kvgpu test scenes" AllowHardMode="false"/>\n'
        '<StartMap File="t01_room.map" Folder="maps/" Pos="PlayerStartArea_1"/>\n')
    (c / "default_main_settings.cfg").write_text(
        '<Main ShowPreMenu="false" ShowMenu="true" ExitMenuDirectly="false" SaveConfig="true" '
        'StartLanguage="english.lang" DefaultProfileName="tester" UpdateLogActive="false" LoadDebugMenu="false" '
        'ForceCacheLoadingAndSkipSaving="false"/>\n'
        '<Screen Width="1280" Height="720" Display="0" FullScreen="false" Vsync="false"/>\n'
        '<MapLoad FastPhysicsLoad="false" FastStaticLoad="false" FastEntityLoad="false"/>\n'
        '<Graphics Gamma="1"/>\n<Engine LimitFPS="false" SleepWhenOutOfFocus="false"/>\n'
        '<Sound Device="-1" Volume="1" MaxChannels="32"/>\n')
    (c / "default_user_settings.cfg").write_text(
        '<Main/>\n<Map/>\n<Player/>\n<Gameplay ShowHints="false" ShowCrosshair="true" ShowSubtitles="true"/>\n<Input/>\n'
        '<Debug ShowFPS="false" ShowSoundPlaying="false" ShowPlayerInfo="false" ShowEntityInfo="false" ShowDebugMessages="false"/>\n')
    (c / "default_user_keys.cfg").write_text("<Keys/>\n")
    (c / "pre_menu.cfg").write_text('<PreMenu skin="gui_default.skin"/>\n')
    font = '{}="menu_gui_default.fnt"'.format
    (c / "game.cfg").write_text(
        '<Input MaxSmoothMousePos="4" PrevSmoothMousePosMul="0.5"/>\n'
        '<Player_Sanity SanityEffectsStart="50" SanityWaveAlphaMul="1" SanityWaveSpeedMul="1"/>\n'
        f'<Player_General {font("FocusTextFont")} FOV="70" NearClipPlane="0.05" FarClipPlane="200" AutoKillYPos="-500" '
        'MaxPrevSpeedsSaved="10" FallDamageSpeed_Min="20" FallDamageSpeed_Med="25" FallSpeed_Max="30" HeadSpinDeacc="10"/>\n'
        '<Player_Body Size="0.7 1.7 0.7" CrouchSize="0.7 1 0.7" Mass="75" GravityForce="0 -20 0" MaxStepSize="0.3" '
        'MaxStepSizeInAir="0.1" StepClimbSpeed="2" MaxNoSlideSlopeAngle="45" MaxPushMass="100" PushForce="20" '
        'CharacterMaxPushMass="100" CharacterPushForce="20" CameraSmoothPosNum="4" CameraPosAdd="0 -0.1 0"/>\n'
        '<Player_Movement_Normal ForwardAcc="8" ForwardDeacc="10" SidewayAcc="8" SidewayDeacc="10" '
        'ForwardOppositeDirAccMul="2" SidewayOppositeDirAccMul="2" MaxForwardSpeed="2" MaxBackwardSpeed="1.5" MaxSidwaySpeed="1.7" RunForwardMul="2" '
        'RunBackwardMul="1.5" RunSidewayMul="1.6" CrouchForwardMul="0.5" CrouchBackwardMul="0.5" CrouchSidewayMul="0.5" '
        'InAirForwardMul="0.7" InAirBackwardMul="0.7" InAirSidewayMul="0.7" JumpStartForce="4" JumpCrouchStartForce="3" '
        'MaxJumpCount="1" WalkMinBobSpeed="4" WalkMaxBobSpeed="8" RunMinBobSpeed="6" RunMaxBobSpeed="10" '
        'CrouchMinBobSpeed="3" CrouchMaxBobSpeed="5" WalkBobMax="0.02 0.04" RunBobMax="0.03 0.06" CrouchBobMax="0.02 0.03" '
        'GroundBounceSize="0.05" GroundBounceSpeed="4" MinHitGroundBounceSpeed="3"/>\n'
        '<Player_Movement_ClimbLedge CheckUpdatesPerSecond="10" CheckMaxPushDist="0.5" ClimbLedgeCheckDistForward="0.4" '
        'ClimbLedgeCheckDistFromTop="0.4" ClimbLedgeCheckDistTopToEnd="0.3"/>\n'
        + (PIGS_CONFIG if game == PIGS else ""))
    (c / "demo.cfg").write_text(f'<DemoEnd {font("MessageFont")} {font("ButtonFont")}/>\n')
    (c / "menu.cfg").write_text(
        f'<Main {font("TopMenuFont")} TopMenuFontRelativeSize="0.03 0.05"/>\n' + "".join(f'<{s} {font("DefaultFont")}/>\n' for s in (
            "Hints", "LoadScreen", "CompletionCounter")) +
        f'<Inventory {font("DefaultFont")} {font("HeaderFont")}/>\n<Journal {font("DefaultFont")} {font("MenuFont")}/>\n'
        f'<Credits {font("NormalFont")} {font("HeaderFont")}/>\n')
    (root / "resources.cfg").write_text(
        "<Resources>" + "".join(f'<Directory Path="/{d}" AddSubDirs="true"/>' for d in
                                ("core", "textures", "materials", "models", "entities", "particles", "maps", "fonts",
                                 "graphics", "sounds", "config")) + "</Resources>\n")
    surface = ('<Material Name="{0}" Elasticity="0.2" StaticFriction="0.6" KineticFriction="0.5" Priority="1" '
               'ElasticityMode="Average" FrictionMode="Average"><ImpactData/><HitData/></Material>')
    (root / "materials.cfg").write_text("<Materials>" + "".join(
        surface.format(n) for n in ("Default", "stone", "wood", "metal", "glass")) + "</Materials>\n")
    write_language(c / "lang" / "base_english.lang", game)
    (c / "lang" / "english.lang").write_text("<LANGUAGE><RESOURCES/></LANGUAGE>\n")


def write_language(path, game):
    """Every text the game code asks for by a literal key, with the key itself as the text."""
    entries = {}
    for source in sorted((Path(__file__).resolve().parents[2] / "engine" / game / "src/game").glob("*.cpp")):
        for category, entry in re.findall(r'kTranslate\(\s*"([^"]+)"\s*,\s*"([^"]+)"', source.read_text(errors="replace")):
            entries.setdefault(category, set()).add(entry)
    path.write_text("<LANGUAGE><RESOURCES/>" + "".join(
        f"<CATEGORY Name={quoteattr(category)}>" + "".join(
            f"<Entry Name={quoteattr(e)}>{escape(e)}</Entry>" for e in sorted(names)) + "</CATEGORY>"
        for category, names in sorted(entries.items())) + "</LANGUAGE>\n")


def read_names():
    sections, current = {}, None
    for line in (Path(__file__).resolve().parent / "gui_names.txt").read_text().splitlines():
        if line.startswith("["):
            current = sections.setdefault(line.strip("[]"), [])
        elif line and not line.startswith("#"):
            current.append(line)
    return sections


def make_gui(root, game):
    names = read_names()
    if game == PIGS:
        names["pictures"] += names["pictures of A Machine for Pigs"]
    g = root / "graphics"
    button = np.zeros((32, 32, 4), np.uint8)
    button[2:-2, 2:-2] = (90, 100, 120, 220)
    button[4:-4, 4:-4] = (150, 160, 180, 220)
    amp = tx.tint(tx.radial(128), (110, 110, 0), (146, 146, 0))
    for name in names["pictures"]:
        path = g / name
        path.parent.mkdir(parents=True, exist_ok=True)
        if path.suffix == ".dds":
            tx.write_dds(path, amp if "ampmap" in name else np.full((64, 64, 4), 255, np.uint8))
        else:
            img = amp if "zoom" in name else button
            if path.suffix == ".jpg":
                tx.Image.fromarray(img[..., :3], "RGB").save(path)
            else:
                tx.write_image(path, img)
    pointer = np.zeros((32, 32, 4), np.uint8)
    for i in range(20):
        pointer[i, : i // 2 + 1] = (240, 240, 240, 255)
    tx.write_image(g / "pointer.tga", pointer)
    sizes = {"DefaultFontHighlightColor": "1 0.8 0.3", "SliderButtonSize": "16 16 0", "MenuSeparatorHeight": "1 0 0"}
    attributes = "".join(f'<Attribute type="{n}" value="{sizes.get(n, "4 4 0" if "Size" not in n else "16 16 0")}"/>'
                         for n in names["attributes"])
    fonts = "".join(f'<Font type="{n}" file="menu_gui_default.fnt" size="18 18" color="{c}"/>' for n, c in
                    (("Default", "0.9 0.9 0.9 1"), ("Disabled", "0.4 0.4 0.4 1"), ("WindowLabel", "1 0.9 0.7 1")))
    gfx = ""
    for n in names["gfx"]:
        if n.startswith("Pointer"):
            gfx += f'<Gfx type="{n}" file="pointer.tga" material="Alpha"/>'
        else:
            size = "8 8" if any(k in n for k in ("Corner", "Border")) else "16 16"
            shade = 0.12 + 0.02 * (sum(map(ord, n)) % 20)
            gfx += f'<Gfx type="{n}" color="{shade:.2f} {shade:.2f} {shade + 0.05:.2f} 0.85" material="Alpha" active_size="{size}"/>'
    skin = (f"<GuiSkin><Attributes>{attributes}</Attributes><Fonts>{fonts}</Fonts>"
            f"<GfxElements>{gfx}</GfxElements></GuiSkin>\n")
    for name in ("gui_main_menu.skin", "gui_default.skin"):
        (g / name).write_text(skin)


def main():
    if len(sys.argv) not in (2, 3) or sys.argv[2:] not in ([], [DESCENT], [PIGS]):
        sys.exit(__doc__)
    root, game = Path(sys.argv[1]), (sys.argv[2:] or [DESCENT])[0]
    for d in ("config/lang", "core/textures", "core/models", "textures", "materials", "models", "entities", "particles", "maps", "fonts",
              "graphics", "sounds", "custom_stories"):
        (root / d).mkdir(parents=True, exist_ok=True)
    rng = np.random.default_rng(SEED)
    make_config(root, game)
    make_materials(root, rng)
    tris = make_models(root)
    make_particles(root)
    make_gui(root, game)
    for name, size in (("font_default", 18), ("game_default", 28), ("menu_default", 32), ("menu_gui_default", 24)):
        tx.write_font(root / "fonts" / f"{name}.fnt", size)
    maps = make_maps(root, rng, game)
    if game == PIGS:
        (root / "sounds" / "EnemySounds.dat").write_text("<Sounds/>\n")
    (root / "maps" / "global.hps").write_text("void OnGameStart()\n{\n}\n")
    (root / "testgame.json").write_text(json.dumps({"maps": maps, "model_triangles": tris}, indent=1) + "\n")
    print(f"{root}: {len(maps)} maps, {sum(1 for p in root.rglob('*') if p.is_file())} files")


if __name__ == "__main__":
    main()

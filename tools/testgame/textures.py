# SPDX-License-Identifier: Apache-2.0
"""Procedural textures, a BC1/BC3 encoder with DDS output, and a drawn font."""
import struct

import numpy as np
from PIL import Image


def noise(size, cells, rng, octaves=4):
    """Tiling value noise in 0..1."""
    out, amp, total = np.zeros((size, size)), 1.0, 0.0
    for o in range(octaves):
        n = min(cells << o, size)
        g = rng.random((n, n))
        t = np.arange(size) * n / size
        i = t.astype(int)
        f = t - i
        f = f * f * (3 - 2 * f)
        a, b = i % n, (i + 1) % n
        top = g[np.ix_(a, a)] * (1 - f) + g[np.ix_(a, b)] * f
        bot = g[np.ix_(b, a)] * (1 - f) + g[np.ix_(b, b)] * f
        out += amp * (top * (1 - f)[:, None] + bot * f[:, None])
        total += amp
        amp /= 2
    return out / total


def tint(gray, dark, light, alpha=None):
    d, l = np.asarray(dark, float), np.asarray(light, float)
    rgb = d + (l - d) * gray[..., None]
    a = np.full(gray.shape, 255.0) if alpha is None else np.asarray(alpha, float) * 255
    return np.dstack([np.clip(rgb, 0, 255), np.clip(a, 0, 255)]).astype(np.uint8)


def bricks(size, rng, rows=8, cols=4):
    y, x = np.mgrid[0:size, 0:size] / size
    row = (y * rows).astype(int)
    u = (x * cols + (row % 2) * 0.5) % cols
    col = u.astype(int)
    shade = rng.random((rows, cols))[row, col] * 0.35 + 0.45
    fy, fx = y * rows - row, u - col
    mortar = (fy < 0.08) | (fx < 0.04)
    g = shade * (0.75 + 0.25 * noise(size, 16, rng))
    return np.where(mortar, 0.25, g)


def planks(size, rng, count=6):
    y, x = np.mgrid[0:size, 0:size] / size
    p = (x * count).astype(int)
    grain = noise(size, 4, rng) * 0.4 + 0.3 * np.sin((y * 6 + rng.random(count)[p]) * 40 * noise(size, 2, rng)) ** 2
    gap = (x * count - p) < 0.04
    return np.where(gap, 0.05, np.clip(grain + 0.3 * rng.random(count)[p], 0, 1))


def radial(size, power=1.0):
    y, x = (np.mgrid[0:size, 0:size] + 0.5) / size * 2 - 1
    return np.clip(1 - np.hypot(x, y), 0, 1) ** power


def _blocks(img):
    h, w = img.shape[:2]
    return img.reshape(h // 4, 4, w // 4, 4, -1).swapaxes(1, 2).reshape(-1, 16, img.shape[2])


def _to565(c):
    c = np.clip(np.rint(c), 0, 255).astype(np.uint32)
    return ((c[:, 0] * 31 + 127) // 255 << 11) | ((c[:, 1] * 63 + 127) // 255 << 5) | ((c[:, 2] * 31 + 127) // 255)


def _from565(v):
    r, g, b = v >> 11 & 31, v >> 5 & 63, v & 31
    return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2], 1).astype(float)


def encode_bc1(img, alpha_block=False):
    """Range fit along the main axis; one-bit alpha below 128 unless alpha_block."""
    b = _blocks(img).astype(float)
    rgb = b[..., :3]
    mean = rgb.mean(1, keepdims=True)
    d = rgb - mean
    axis = np.einsum("nij,nik->njk", d, d) @ np.ones(3)
    norm = np.linalg.norm(axis, axis=1, keepdims=True)
    axis = np.where(norm > 1e-6, axis / np.maximum(norm, 1e-6), np.ones(3) / 3 ** 0.5)
    t = np.einsum("nij,nj->ni", d, axis)
    lo, hi = mean[:, 0] + axis * t.min(1)[:, None], mean[:, 0] + axis * t.max(1)[:, None]
    c0, c1 = _to565(hi), _to565(lo)
    c0, c1 = np.maximum(c0, c1), np.minimum(c0, c1)
    holes = np.zeros(len(b), bool) if alpha_block else (b[..., 3] < 128).any(1)
    c0, c1 = np.where(holes, c1, c0), np.where(holes, c0, c1)
    p0, p1 = _from565(c0), _from565(c1)
    three = (c0 <= c1)[:, None]
    p2 = np.where(three, (p0 + p1) / 2, (2 * p0 + p1) / 3)
    p3 = np.where(three, 1e4, (p0 + 2 * p1) / 3)
    pal = np.stack([p0, p1, p2, p3], 1)
    sel = ((rgb[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1)
    if not alpha_block:
        sel = np.where(b[..., 3] < 128, 3, sel)
    bits = (sel.astype(np.uint64) << (2 * np.arange(16, dtype=np.uint64))).sum(1)
    out = np.zeros(len(b), dtype=[("c0", "<u2"), ("c1", "<u2"), ("sel", "<u4")])
    out["c0"], out["c1"], out["sel"] = c0, c1, bits.astype(np.uint32)
    return out


def encode_bc3(img):
    a = _blocks(img)[..., 3].astype(float)
    a0, a1 = a.max(1), a.min(1)
    a0 = np.where(a0 == a1, np.minimum(a1 + 1, 255), a0)
    a1 = np.where(a0 == a1, a0 - 1, a1)
    w = np.array([7, 0, 6, 5, 4, 3, 2, 1]) / 7
    pal = a0[:, None] * w + a1[:, None] * (1 - w)
    sel = np.abs(a[:, :, None] - pal[:, None]).argmin(-1).astype(np.uint64)
    bits = (sel << (3 * np.arange(16, dtype=np.uint64))).sum(1)
    alpha = (a0.astype(np.uint64) | a1.astype(np.uint64) << np.uint64(8) | bits << np.uint64(16)).astype("<u8")
    colour = encode_bc1(img, alpha_block=True)
    out = np.zeros(len(a), dtype=[("alpha", "<u8"), ("colour", colour.dtype)])
    out["alpha"], out["colour"] = alpha, colour
    return out


def _mips(img):
    while True:
        yield img
        h, w = img.shape[:2]
        if min(h, w) <= 4:
            return
        img = img.reshape(h // 2, 2, w // 2, 2, 4).astype(float).mean((1, 3)).round().astype(np.uint8)


def write_dds(path, faces, fourcc=b"DXT1"):
    """faces: one RGBA image, or six for a cube map (+X -X +Y -Y +Z -Z)."""
    faces = [faces] if isinstance(faces, np.ndarray) else list(faces)
    encode = encode_bc1 if fourcc == b"DXT1" else encode_bc3
    chains = [[encode(m).tobytes() for m in _mips(f)] for f in faces]
    h, w = faces[0].shape[:2]
    cube = len(faces) == 6
    head = struct.pack("<4s7I44x", b"DDS ", 124, 0x000A1007, h, w, len(chains[0][0]), 0, len(chains[0]))
    head += struct.pack("<2I4s5I", 32, 4, fourcc, 0, 0, 0, 0, 0)
    head += struct.pack("<5I", 0x401008, 0xFE00 if cube else 0, 0, 0, 0)
    path.write_bytes(head + b"".join(b"".join(c) for c in chains))


def write_image(path, rgba):
    Image.fromarray(rgba, "RGBA").save(path)


# Sixteen-segment lettering, drawn here so that no font file is needed.
_SEG = {"a": (0, 0, 1, 0), "b": (1, 0, 1, 1), "c": (1, 1, 1, 2), "d": (0, 2, 1, 2), "e": (0, 1, 0, 2),
        "f": (0, 0, 0, 1), "g": (0, 1, .5, 1), "h": (.5, 1, 1, 1), "i": (0, 0, .5, 1), "j": (.5, 0, .5, 1),
        "k": (1, 0, .5, 1), "l": (.5, 1, 1, 2), "m": (.5, 1, .5, 2), "n": (.5, 1, 0, 2),
        "p": (.45, 1.95, .55, 1.95), "q": (.55, 1.9, .35, 2.3), "t": (.45, .7, .55, .7)}
_GLYPHS = dict(zip("0123456789", "abcdefkn bck abdegh abcdgh bcfgh acdfgh acdefgh abc abcdefgh abcdfgh".split()))
_GLYPHS.update(dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    "abcefgh abcdhjm adef abcdjm adefg aefg acdefh bcefgh adjm bcde efgkl def bcefik bcefil abcdef "
    "abefgh abcdefl abefghl acdfgh ajm bcdef efkn bcefln ikln ikm adkn".split())))
_GLYPHS.update(dict(zip("abcdefghijklmnopqrstuvwxyz",
    "cdegm cdefg degh bcdegh aefgd aefg abcdfg cefgh m cd efgkl ef cegmh cegh cdegh abefg abcfg eg "
    "dghl defg cde en cemd ikln bcdfg dgn".split())))
_GLYPHS.update({".": "p", ",": "q", ":": "tp", ";": "tq", "!": "jp", "?": "abhmp", "-": "gh", "+": "ghjm",
                "=": "ghd", "/": "kn", "\\": "il", "(": "kl", ")": "in", "[": "adef", "]": "abcd", "'": "j",
                '"': "fj", "_": "d", "*": "ghijklmn", "%": "fckn", "#": "ghjmbc", "<": "kl", ">": "in",
                "|": "jm", "&": "adegiln", "@": "abdefhj", "$": "acdfghjm", "~": "gh", "^": "ln", "`": "i",
                "{": "gkl", "}": "hin", " ": ""})


def write_font(path, size):
    """AngelCode XML font plus a TGA page."""
    from PIL import ImageDraw
    ss, cw, ch = 4, max(size // 2, 6), size
    line = max(size // 12, 1)
    cell = (cw + 2, ch + 2)
    cols = 16
    rows = (len(_GLYPHS) + cols - 1) // cols
    w = h = 64
    while w < cols * cell[0]:
        w *= 2
    while h < rows * cell[1]:
        h *= 2
    page = Image.new("L", (w * ss, h * ss))
    draw = ImageDraw.Draw(page)
    chars = []
    pad = line + size * 0.06
    gw, gh = cw - 2 * pad, (ch * 0.8 - 2 * pad) / 2
    for n, (c, segs) in enumerate(sorted(_GLYPHS.items())):
        x, y = n % cols * cell[0], n // cols * cell[1]
        for s in segs:
            x0, y0, x1, y1 = _SEG[s]
            draw.line([((x + pad + x0 * gw) * ss, (y + pad + y0 * gh) * ss),
                       ((x + pad + x1 * gw) * ss, (y + pad + y1 * gh) * ss)], fill=255, width=line * ss)
        chars.append(f'<char id="{ord(c)}" x="{x}" y="{y}" width="{cw}" height="{ch}" xoffset="0" '
                     f'yoffset="0" xadvance="{cw}" page="0" chnl="15"/>')
    a = np.asarray(page.resize((w, h), Image.BOX))
    rgba = np.dstack([np.full_like(a, 255)] * 3 + [a])
    write_image(path.with_name(path.stem + "_0.tga"), rgba)
    path.write_text(f'<?xml version="1.0"?>\n<font><info face="{path.stem}" size="{size}"/>'
                    f'<common lineHeight="{ch}" base="{int(ch * 0.8)}" scaleW="{w}" scaleH="{h}" pages="1"/>'
                    f'<pages><page id="0" file="{path.stem}_0.tga"/></pages>'
                    f'<chars count="{len(chars)}">{"".join(chars)}</chars></font>\n')

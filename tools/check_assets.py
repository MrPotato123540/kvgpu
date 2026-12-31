#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Refuse game content in the repository.

Looks at file names and at the first bytes of every file, so a renamed asset
is found too. `scenes/` may hold our own generated content. Files under
`engine/` that belong to the source release are listed, with their hash, in
tools/asset_allowlist.txt.

  check_assets.py             files tracked in the working tree
  check_assets.py --staged    the index (used by the pre-commit hook)
  check_assets.py --history   every blob in the history of the current commit
  check_assets.py --all       every blob in the history of every branch and tag
"""
import argparse
import hashlib
import pathlib
import subprocess
import sys

EXTENSIONS = {
    # models, animations, maps, entities, physics, particles
    ".dae", ".msh", ".anm", ".fbx", ".3ds", ".ma", ".mb", ".max", ".blend", ".map", ".map_cache", ".ent",
    ".expobj", ".cha", ".flp", ".rope", ".snt", ".ps", ".mat", ".nodes", ".part",
    # scripts, texts, saves, configuration containers
    ".hps", ".lang", ".sav", ".lit",
    # images and textures
    ".dds", ".tga", ".png", ".jpg", ".jpeg", ".bmp", ".gif", ".ico", ".icns", ".psd", ".tif", ".tiff", ".webp",
    # audio and video
    ".ogg", ".ogv", ".wav", ".mp3", ".flac", ".fev", ".fsb", ".avi", ".mp4", ".webm", ".mkv", ".mpg", ".wmv",
    # fonts and shaders
    ".fnt", ".ttf", ".otf", ".vs", ".fs", ".gs", ".glsl", ".vert", ".frag", ".cg", ".gxp", ".h2gxp",
    # captures and archives that could carry any of the above
    ".trace", ".apitrace", ".rdc", ".zip", ".7z", ".rar", ".gz", ".xz", ".bz2", ".tar", ".tgz", ".pak",
}
MAGIC = [
    (b"DDS ", "DDS texture"), (b"OggS", "Ogg stream"), (b"RIFF", "RIFF audio/video"), (b"\x89PNG", "PNG image"),
    (b"\xff\xd8\xff", "JPEG image"), (b"GIF8", "GIF image"), (b"Kaydara FBX", "FBX model"), (b"8BPS", "Photoshop image"),
    (b"PK\x03\x04", "ZIP archive"), (b"\x1f\x8b\x08", "gzip archive"), (b"\xfd7zXZ", "xz archive"),
    (b"7z\xbc\xaf", "7z archive"), (b"Rar!", "RAR archive"), (b"\x00\x01\x00\x00\x00", "TrueType font"),
    (b"OTTO", "OpenType font"), (b"\x7fELF", "compiled binary"), (b"fLaC", "FLAC audio"), (b"BM", None),
]
XML_ROOTS = [(b"<COLLADA", "COLLADA model"), (b"<Level", "level map"), (b"<Entity", "entity"), (b"<Material", "material"),
             (b"<ParticleSystem", "particle system"), (b"<LANGUAGE", "language file"), (b"<SOUNDENTITY", "sound entity")]
FREE_PREFIXES = ("scenes/",)
ROOT = pathlib.Path(__file__).resolve().parent.parent


def git(*args, data=None):
    return subprocess.run(["git", "-C", str(ROOT), *args], input=data, stdout=subprocess.PIPE, check=True).stdout


def problem(path, data):
    """Return why a file is refused, or None."""
    if path.startswith(FREE_PREFIXES):
        return None
    name = path.lower()
    for ext in EXTENSIONS:
        if name.endswith(ext):
            return f"extension {ext}"
    for magic, what in MAGIC:
        if data.startswith(magic):
            if magic == b"BM":  # two letters are too common: check the BMP header size field as well
                if len(data) > 18 and data[14] in (12, 40, 108, 124) and data[15:18] == b"\0\0\0":
                    return "content is a BMP image"
                continue
            return f"content is a {what}"
    head = data[:512].lstrip(b"\xef\xbb\xbf \t\r\n")
    if head.startswith(b"<?xml"):
        head = head.split(b"?>", 1)[-1].lstrip()
    for root, what in XML_ROOTS:
        if head.startswith(root):
            return f"content is a {what}"
    if b"\0" in data[:8192] and not data.startswith((b"\xff\xfe", b"\xfe\xff")):
        return "binary file"
    return None


def load_allowlist():
    allowed = set()
    for line in (ROOT / "tools/asset_allowlist.txt").read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        if line:
            digest, path = line.split(None, 1)
            allowed.add((digest, path))
    return allowed


def blobs(mode):
    """Yield (path, bytes) for the files of the chosen mode."""
    if mode in ("history", "all"):
        entries = [line.split(b" ", 1) for line in git("rev-list", "--objects", "--all" if mode == "all" else "HEAD").splitlines() if b" " in line]
    else:
        entries = []
        for line in git("ls-files", "-s", "-z").split(b"\0"):
            if line and not line.startswith(b"160000"):
                meta, path = line.split(b"\t", 1)
                entries.append([meta.split()[1], path])
        if mode == "tree":
            for _, path in entries:
                file = ROOT / path.decode()
                if file.is_file() and not file.is_symlink():
                    yield path.decode(), file.read_bytes()
            return
    process = subprocess.Popen(["git", "-C", str(ROOT), "cat-file", "--batch"], stdin=subprocess.PIPE,
                               stdout=subprocess.PIPE)
    for oid, path in entries:
        process.stdin.write(oid + b"\n")
        process.stdin.flush()
        header = process.stdout.readline().split()
        data = process.stdout.read(int(header[2]))
        process.stdout.read(1)
        if header[1] == b"blob":
            yield path.decode(errors="replace"), data
    process.stdin.close()
    process.wait()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--staged", dest="mode", action="store_const", const="staged")
    group.add_argument("--history", dest="mode", action="store_const", const="history")
    group.add_argument("--all", dest="mode", action="store_const", const="all")
    parser.set_defaults(mode="tree")
    mode = parser.parse_args().mode
    allowed = load_allowlist()
    count = bad = 0
    for path, data in blobs(mode):
        count += 1
        why = problem(path, data)
        if why and (hashlib.sha256(data).hexdigest(), path) not in allowed:
            print(f"REFUSED {path}: {why}")
            bad += 1
    print(f"asset check ({mode}): {count} files, {bad} refused")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())

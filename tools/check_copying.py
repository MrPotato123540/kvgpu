#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Look for code copied between engine/ and the parts under other licences.

engine/ is GPL-3.0, kernel/ is GPL-2.0-only and the rest is Apache-2.0, so
nothing outside engine/ may hold code from it. The check also wants a licence
line at the top of every file of our own. It compares the files as rows of
tokens, without comments and layout, and reports every row of 24 equal tokens.
It cannot see a renamed variable.
"""
import pathlib
import re
import subprocess
import sys

LENGTH = 24
OURS = ("rtl", "model", "libkvgpu", "kernel", "tb", "spec", "tools", "vivado")
MARKED = OURS + ("yocto", ".github", ".githooks")
UNMARKED = (".md", ".txt", ".json", ".config", "_defconfig", "LICENSE")
SUFFIXES = (".c", ".cpp", ".h", ".hpp", ".inl", ".sv", ".v", ".py", ".frag", ".vert")
TOKEN = re.compile(r"[A-Za-z_]\w*|\d\w*|[^\s\w]")
ROOT = pathlib.Path(__file__).resolve().parent.parent


def tokens(path):
    text = (ROOT / path).read_text(errors="replace")
    text = re.sub(r"/\*.*?\*/|//[^\n]*|^\s*#\s*include[^\n]*", "", text, flags=re.S | re.M)
    return TOKEN.findall(text.replace("\\n", " ").replace('"', " ")) # shaders are strings in the engine


def rows(path):
    t = tokens(path)
    for i in range(len(t) - LENGTH + 1):
        row = tuple(t[i:i + LENGTH])
        if sum(x[0].isalpha() for x in row) > 2: # not a table of numbers
            yield row


def main():
    every = subprocess.run(["git", "-C", str(ROOT), "ls-files"], capture_output=True, text=True, check=True).stdout.split()
    files = [f for f in every if f.endswith(SUFFIXES)]
    ours = [f for f in files if f.split("/")[0] in OURS]
    # Our own back end in the engine may look like our own library.
    engine = [f for f in files if f.startswith("engine/") and "KvGpu" not in f]
    seen = {}
    for f in ours:
        for row in rows(f):
            seen.setdefault(row, f)
    found = {}
    for f in engine:
        for row in rows(f):
            if row in seen:
                found.setdefault((seen[row], f), " ".join(row))
    for (a, b), row in sorted(found.items()):
        print(f"{a} and {b} share: {row}")
    unmarked = [f for f in every if f.split("/")[0] in MARKED and not f.endswith(UNMARKED)
                and "SPDX-License-Identifier:" not in "".join((ROOT / f).read_text().splitlines(True)[:3])]
    for f in unmarked:
        print(f"{f} has no licence line")
    print(f"copy check: {len(ours)} files against {len(engine)} in engine/, {len(found)} pairs share {LENGTH} tokens")
    return 1 if found or unmarked else 0


if __name__ == "__main__":
    sys.exit(main())

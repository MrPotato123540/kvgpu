#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Count the work one fragment costs in each scene program (task F2.1).

usage: count_ops.py [--write docs/shader_olcum.md]

Every program is translated to GLSL, compiled to SPIR-V and optimised with the
uniforms of a named configuration compiled in, so that dead branches vanish.
Vector instructions count once per component. Needs glslangValidator,
spirv-opt and spirv-dis.
"""
import argparse
import collections
import re
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from engine_shaders import EngineShaders  # noqa: E402

LIT = {"uHasDiffuse": "1.0", "uAuxMode": "0.0", "uCoverage": "1.0", "uEmissionOnly": "0.0", "uActiveLightCount": "1.0",
       "uFogEnabled": "1.0", "uFogFalloff": "1.0", "uInverseGamma": "1.0"}
BLEND = {"uHasDiffuse": "1.0", "uCoverage": "1.0", "uFogEnabled": "1.0", "uFogFalloff": "1.0", "uInverseGamma": "1.0"}
POINT = {"uLightDirectionCone0": "0.0,0.0,1.0,-1.0"}
CONFIGS = (
    ("Solid", "ışıksız, sisli", {**LIT, "uActiveLightCount": "0.0"}),
    ("Solid", "1 nokta ışık, sisli", {**LIT, **POINT}),
    ("Solid", "1 spot ışık, sisli", LIT),
    ("Solid", "1 spot ışık, sis, ışıma dokusu, dither", {**LIT, "uAuxMode": "2.0", "uCoverage": "0.5"}),
    ("LitDecal", "1 spot ışık, sisli", LIT),
    ("Translucent", "Add, sisli", {**BLEND, "uBlendMode": "1.0"}),
    ("Translucent", "Alpha, sisli", {**BLEND, "uBlendMode": "4.0"}),
    ("SkyBox", "gamma yok", {"uInverseGamma": "1.0"}),
    ("SceneComposite", "gamma 1,2", {"uInverseGamma": "1.2"}),
    ("SceneEffectsComposite", "bütün efektler açık", {"uInverseGamma": "1.2", "uDistortionAlpha": "1.0,1.0",
                                                     "uRadialBlur": "0.1,0.1", "uSepiaAmount": "1.0"}),
    ("ImageTrailAccum", "bozulma açık", {"uDistortionAlpha": "1.0,1.0"}),
)
COLUMNS = ("doku", "çarpma", "toplama", "bölme", "kök", "üs", "sin", "karşılaştırma")



def count(assembly):
    types, value_type, total = {}, {}, collections.Counter()
    for line in assembly.splitlines():
        m = re.match(r"\s*(%\S+) = (Op\w+)\s*(.*)", line)
        if not m:
            continue
        result, op, rest = m.group(1), m.group(2), m.group(3).split()
        if op in ("OpTypeFloat", "OpTypeInt", "OpTypeBool"):
            types[result] = 1
        elif op == "OpTypeVector":
            types[result] = int(rest[1])
        elif rest and rest[0] in types:
            n = value_type[result] = types[rest[0]]
            size = value_type.get(rest[1], n) if len(rest) > 1 else n
            if op.startswith("OpImageSample"):
                total["doku"] += 1
            elif op in ("OpFMul", "OpVectorTimesScalar"):
                total["çarpma"] += n
            elif op in ("OpFAdd", "OpFSub"):
                total["toplama"] += n
            elif op == "OpDot":
                total["çarpma"] += size
                total["toplama"] += size - 1
            elif op == "OpFDiv":
                total["bölme"] += n
            elif op.startswith("OpFOrd") or op == "OpSelect":
                total["karşılaştırma"] += n
            elif op == "OpExtInst":
                f, arg = rest[2], value_type.get(rest[3], 1)
                if f == "Normalize":
                    total["çarpma"] += 2 * arg
                    total["toplama"] += arg - 1
                    total["kök"] += 1
                elif f == "Length":
                    total["çarpma"] += arg
                    total["toplama"] += arg - 1
                    total["kök"] += 1
                elif f in ("Sqrt", "InverseSqrt"):
                    total["kök"] += n
                elif f in ("Pow", "Exp2", "Log2"):
                    total["üs"] += n
                elif f == "Sin":
                    total["sin"] += n
                elif f == "FMix":
                    total["çarpma"] += n
                    total["toplama"] += 2 * n
                elif f in ("FMax", "FMin", "FClamp", "NClamp", "FAbs", "Floor", "Fract", "FSign"):
                    total["karşılaştırma"] += n * (2 if "Clamp" in f else 1)
                else:
                    raise ValueError("uncounted function " + f)
    return total


def measure(shaders, program, constants, work):
    source = work / "s.frag"
    source.write_text(shaders.glsl(program, "fragment", constants))
    subprocess.run(["glslangValidator", "-G", "--auto-map-locations", "--auto-map-bindings", "-o", work / "s.spv", source],
                   check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["spirv-opt", "-O", "--loop-unroll", "-O", work / "s.spv", "-o", work / "o.spv"], check=True)
    return count(subprocess.run(["spirv-dis", "--raw-id", work / "o.spv"], check=True, capture_output=True, text=True).stdout)


def report(rows):
    lines = ["# Shader ölçümü", "",
             "Bu tabloyu `tools/shaders/count_ops.py --write docs/shader_olcum.md` üretir, elle değiştirilmez.", "",
             "Handyman'in varsayılan ayarda kullandığı 7 sahne programının bir pikselde yaptığı iş. Shader metni GLSL'e çevrilir, "
             "SPIR-V'ye (ekran kartı sürücülerinin ara dili) derlenir ve o durumda sabit olan ayarlar metne gömülüp sadeleştirilir. "
             "Üç bileşenli bir çarpma 3 sayılır. Hepsi ölçüm.", "",
             "| Program | Durum | " + " | ".join(COLUMNS) + " |", "|---|---|" + "---:|" * len(COLUMNS)]
    for program, name, total in rows:
        lines.append(f"| {program} | {name} | " + " | ".join(str(total[c]) for c in COLUMNS) + " |")
    lines += ["", "`kök` karekök ve ters karekök, `üs` üs alma ve 2 tabanında logaritma, `karşılaştırma` seçme, alt ve üst sınır "
              "işlemleridir. Sis eğrisi, ışık sönümü ve gamma donanımda tablodan okunacağı için oradaki işlem sayısı bu tablodan azdır.", ""]
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--write")
    args = parser.parse_args()
    shaders = EngineShaders()
    with tempfile.TemporaryDirectory() as d:
        rows = [(p, name, measure(shaders, p, constants, Path(d))) for p, name, constants in CONFIGS]
    text = report(rows)
    if args.write:
        Path(args.write).write_text(text)
    else:
        print(text)


if __name__ == "__main__":
    main()

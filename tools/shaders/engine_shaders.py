# SPDX-License-Identifier: Apache-2.0
"""Desktop GLSL versions of the engine's forward shaders.

The engine keeps them as Cg text for the Vita compiler. They are translated at
run time by simple text rules, so no shader text is copied into this tree.
"""
import re
import subprocess
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
CORE = REPO / "engine/HPL2/core"
# The seven scene programs of the default settings.
PROGRAMS = ("Solid", "LitDecal", "Translucent", "SkyBox", "SceneComposite", "SceneEffectsComposite", "ImageTrailAccum")
PREFIX_END = "varying out float4 gl_FragColor : COLOR;\n#endif\n"
TYPES = {"float2": "vec2", "float3": "vec3", "float4": "vec4", "float4x4": "mat4", "float3x3": "mat3",
         "samplerCUBE": "samplerCube"}
CALLS = {"tex2D": "texture", "texCUBE": "texture", "texture2D": "texture", "textureCube": "texture", "lerp": "mix",
         "frac": "fract"}


class EngineShaders:
    def __init__(self):
        self.work = tempfile.TemporaryDirectory()
        self.tool = Path(self.work.name) / "dump_sources"
        subprocess.run(["g++", "-std=c++11", "-I", CORE / "include", Path(__file__).with_name("dump_sources.cpp"),
                        CORE / "sources/impl/VitaGxmForwardShaderSources.cpp", "-o", self.tool], check=True)
        header = (CORE / "include/impl/VitaGxmForwardProgramPolicy.h").read_text(errors="replace")
        body = re.search(r"enum eVitaGxmForwardProgram\s*\{(.*?)\}", header, re.S).group(1)
        body = re.sub(r"/\*.*?\*/|//[^\n]*", "", body, flags=re.S)
        self.numbers = {n.strip().split("=")[0].strip().replace("eVitaGxmForwardProgram_", ""): i
                        for i, n in enumerate(body.split(","))}

    def cg(self, program, stage):
        text = subprocess.run([self.tool, str(self.numbers[program]), stage], check=True, capture_output=True, text=True).stdout
        return text.split(PREFIX_END, 1)[-1]

    def glsl(self, program, stage, constants=None):
        """constants: uniform name -> value, compiled in instead of being set."""
        text = self.cg(program, stage)
        text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        text = re.sub(r"\s*:\s*TEXUNIT\d+", "", text)
        text = _entry_point(text)
        text = re.sub(r"\bvgl in\b", "in", text)
        text = re.sub(r"\bVOUT\((\w+ \w+),\s*\d\);", r"out \1;", text)
        text = re.sub(r"\bVIN\((\w+ \w+),\s*\d\);", r"in \1;", text)
        for old, new in {**TYPES, **CALLS}.items():
            text = re.sub(rf"\b{old}\b", new, text)
        text = re.sub(r"\bmul\((\w+),\s*(\w+)\)", r"(\2*\1)", text)
        for name in ("ModelViewProjectionMatrix", "ModelViewMatrix", "NormalMatrix"):
            text = text.replace("gl_" + name, "u" + name)
        if stage == "fragment" and "packedFalloffMode" in text:
            # cRendererVitaForward adds 9 * n when the attenuation is raised to n / 8.
            text, n = re.subn(r"(float spotMode=)", r"float power=floor(packedFalloffMode/9.0);\npackedFalloffMode-=power*9.0;\n\1", text)
            text, m = re.subn(r"(float attenuation=[^;]*;\n)", r"\1if(power>0.5)attenuation=pow(attenuation,power/8.0);\n", text)
            if n != 1 or m != 1:
                raise ValueError(f"{program}: falloff not found")
        for name, value in (constants or {}).items():
            text, n = re.subn(rf"\buniform (\w+) {name};", rf"const \1 {name}=\1({value});", text)
            if n != 1:
                raise ValueError(f"{program} has no uniform {name}")
        head = "#version 330\n#define vglMul(a,b) ((a)*(b))\n#define saturate(x) clamp(x,0.0,1.0)\n"
        if stage == "fragment":
            text = text.replace("gl_FragColor", "oColor")
            head += "out vec4 oColor;\n"
        else:
            # Rows are stored top first, as the hardware does.
            text = text.rstrip()
            text = text[:text.rindex("}")] + "gl_Position.y=-gl_Position.y;\n}\n"
        return head + text


def _entry_point(text):
    """Cg entry points take their inputs and uniforms as parameters."""
    match = re.search(r"\b(void|float4) main\(([^)]*)\)\s*(:\s*COLOR)?\s*\{", text)
    if not match or not match.group(2).strip():
        return text
    declarations = ""
    for parameter in match.group(2).split(","):
        parameter = parameter.split(":")[0].strip()
        if not re.match(r"(uniform|out|in) ", parameter):
            parameter = "in " + parameter
        if "gl_Position" not in parameter:
            declarations += parameter + ";\n"
    if match.group(1) == "void":
        return text[:match.start()] + declarations + "void main()\n{" + text[match.end():]
    return (text[:match.start()] + declarations + "vec4 cgMain()\n{" + text[match.end():] +
            "void main()\n{\noColor=cgMain();\n}\n")


# The interface programs do no more than this.
GUI = {
    "vertex": "#version 330\nuniform mat4 uModelViewProjectionMatrix;\nin vec4 aPosition;\nin vec4 aColor;\nin vec3 aTexCoord0;\n"
              "out vec4 vColor;\nout vec2 vUv;\nvoid main()\n{\ngl_Position = uModelViewProjectionMatrix * aPosition;\n"
              "gl_Position.y = -gl_Position.y;\nvColor = aColor;\nvUv = aTexCoord0.xy;\n}\n",
    "GuiColor": "#version 330\nin vec4 vColor;\nin vec2 vUv;\nout vec4 oColor;\nvoid main() { oColor = vColor; }\n",
    "GuiTexture": "#version 330\nuniform sampler2D uTexture;\nin vec4 vColor;\nin vec2 vUv;\nout vec4 oColor;\n"
                  "void main() { oColor = texture(uTexture, vUv) * vColor; }\n",
}

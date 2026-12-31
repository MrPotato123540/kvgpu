#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Turns the floating point programs of the geometry unit into hardware.

A program is a list of operations on 32-bit numbers. The scheduler gives every
operation a clock and an arithmetic unit so that a new item (a vertex or a
triangle) can start every II clocks: an operation at clock t occupies its unit
at t mod II for ever (modulo scheduling). Results go into ring memories, one
word per clock, and an operand is "what unit X produced d clocks ago".

usage: gen_geom.py [--check]      writes rtl/kv_prog_*.sv
"""
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
RING = 64  # words of a ring memory
GAP = 3    # clocks from a result on the unit's output to its use as operand

# class: (latency per result, module)
LATENCY = {"mul": [5], "add": [6], "rcp": [12], "rsqrt": [6], "maxabs": [1], "i2f": [3], "fix": [4], "load": [2, 2, 2, 8, 8],
           "out": [0], "put": [0]}
OPERANDS = {"mul": 2, "add": 2, "rcp": 1, "rsqrt": 1, "maxabs": 2, "fix": 1, "out": 1, "put": 1, "i2f": 0, "load": 0}
COMMUTES = {"mul", "add", "maxabs"}


class Term:
    """An operand: a source with an optional sign change and power of two."""

    def __init__(self, src, neg=False, scale=0):
        self.src, self.neg, self.scale = src, neg, scale

    def __neg__(self):
        return Term(self.src, not self.neg, self.scale)

    def times2(self, n):
        return Term(self.src, self.neg, self.scale + n)


class Op:
    def __init__(self, cls, args, info=None, at=None):
        self.cls, self.args, self.info, self.fixed = cls, args, info, at
        self.t = self.unit = None

    def result(self, k=0):
        return Term((self, k))


def const(i):
    return Term(("const", i))


def given(word, sky=None):  # input word; another one in sky mode
    return Term(("in", word, word if sky is None else sky))


def literal(v):
    return Term(("lit", v))


class Program:
    def __init__(self, name, ii, units, about):
        self.name, self.ii, self.units, self.about = name, ii, units, about
        self.ops, self.watches = [], []

    def op(self, cls, *args, info=None, at=None):
        o = Op(cls, list(args), info, at)
        self.ops.append(o)
        return o

    def mul(self, a, b):
        return self.op("mul", a, b).result()

    def add(self, a, b):
        return self.op("add", a, b).result()

    def sub(self, a, b):
        return self.add(a, -b)

    def dot(self, pairs):
        p = [self.mul(a, b) for a, b in pairs]
        left = self.add(p[0], p[1])
        return left if len(p) == 2 else self.add(left, p[2] if len(p) == 3 else self.add(p[2], p[3]))

    def out(self, index, value, cls="out"):
        self.op(cls, value, info=index)

    def watch(self, name, index, value):  # the result, on the clock when the unit gives it
        self.watches.append((name, index, value.src))

    # ---- scheduling
    def ready(self, op):
        t = 2
        for a in op.args:
            if isinstance(a.src[0], Op):
                t = max(t, a.src[0].t + LATENCY[a.src[0].cls][a.src[1]] + GAP)
        return t

    def schedule(self):
        users = {o: [] for o in self.ops}
        for o in self.ops:
            for a in o.args:
                if isinstance(a.src[0], Op):
                    users[a.src[0]].append(o)
        height = {}
        for o in reversed(self.ops):
            height[o] = max([height[u] + max(LATENCY[o.cls]) + GAP for u in users[o]], default=0)
        taken = set()
        self.ports = {}  # (class, unit, port) -> sources
        self.dynamic = {}
        done = set()
        for o in self.ops:
            if o.fixed is not None:
                o.t, o.unit = o.fixed, 0
                taken.add((o.cls, 0, o.t % self.ii))
                done.add(o)
        left = [o for o in self.ops if o not in done]
        while left:
            able = [o for o in left if all(not isinstance(a.src[0], Op) or a.src[0] in done for a in o.args)]
            o = max(able, key=lambda x: (height[x] - 0.01 * self.ready(x), -self.ops.index(x)))
            t = self.ready(o)
            limit = self.ii if o.cls == "i2f" else 10 ** 6  # its inputs change after II clocks
            best = None
            while best is None:
                if t > 1000 or t >= limit:
                    raise SystemExit(f"{self.name}: no place for {o.cls} at {t}")
                for unit in range(self.units[o.cls]):
                    if (o.cls, unit, t % self.ii) in taken:
                        continue
                    for swap in ((False, True) if o.cls in COMMUTES else (False,)):
                        args = o.args[::-1] if swap else o.args
                        cost = sum(self.kind(a) not in self.ports.get((o.cls, unit, p), {}) for p, a in enumerate(args))
                        if best is None or cost < best[0]:
                            best = (cost, unit, args)
                if best is None:
                    t += 1
            _, o.unit, o.args = best
            o.t = t
            taken.add((o.cls, o.unit, t % self.ii))
            for p, a in enumerate(o.args):
                self.ports.setdefault((o.cls, o.unit, p), {})[self.kind(a)] = None
                if isinstance(a.src[0], Op):
                    age = t - 2 - (a.src[0].t + LATENCY[a.src[0].cls][a.src[1]])
                    if not 1 <= age < RING:
                        raise SystemExit(f"{self.name}: a result waits {age} clocks")
            done.add(o)
            left.remove(o)
        self.length = max([o.t for o in self.ops] + [w[2][0].t + LATENCY[w[2][0].cls][w[2][1]] for w in self.watches]) + 2
        self.input_end = max([o.t for o in self.ops for a in o.args if a.src[0] == "in"], default=0)

    @staticmethod
    def kind(term):
        s = term.src
        if isinstance(s[0], Op):
            return ("ring", s[0].cls, s[0].unit, s[1])
        return (s[0],)

    # ---- hardware
    def emit(self):
        ii = self.ii
        pb = max(1, (ii - 1).bit_length())
        stages = self.length // ii + 1
        uses_in = any(k == ("in",) for p in self.ports.values() for k in p)
        uses_const = any(k == ("const",) for p in self.ports.values() for k in p)
        has = {o.cls for o in self.ops}
        names = sorted({w[0] for w in self.watches})
        L = []
        w = L.append
        w("// SPDX-License-Identifier: Apache-2.0")
        w("// Generated by tools/gen_geom.py. Do not edit.")
        w(f"// {self.about}")
        w(f"// A new item every {ii} clocks, finished after {self.length}. Units: " +
          ", ".join(f"{n} {c}" for c, n in self.units.items() if c in ("mul", "add", "rcp", "rsqrt")) + ".")
        w(f"module kv_prog_{self.name}")
        w("  import kv_fp_pkg::*;")
        w("#(")
        w("  parameter int TAG = 6")
        w(") (")
        w("  input  logic             clk,")
        w("  input  logic             rst,")
        w("  output logic             ready,      // an item can start in this clock")
        w("  input  logic             start,")
        w("  input  logic [TAG-1:0]   start_tag,")
        if uses_const:
            w("  input  logic             const_we,   // state words")
            w("  input  logic [6:0]       const_addr,")
            w("  input  logic [31:0]      const_data,")
        if uses_in:
            w("  input  logic             sky,")
            w("  input  logic [1:0]       start_bank, // input words of the item: {bank, word}")
            w("  input  logic             in_we,")
            w("  input  logic [5:0]       in_addr,")
            w("  input  logic [31:0]      in_data,")
            w("  output logic             in_done,    // an item's input words are free again")
        if "i2f" in has:
            n = 1 + max(o.info for o in self.ops if o.cls == "i2f")
            w(f"  input  logic [{n - 1}:0][43:0] ints,       // signed; stable for {ii} clocks from the start on")
        if "load" in has:
            w("  output logic             load,")
            w("  output logic [4:0]       load_index,")
            w("  output logic [TAG-1:0]   load_tag,")
            used = {k[3] for ks in self.ports.values() for k in ks if k[:2] == ("ring", "load")}
            for k, r in enumerate(("a", "b", "c", "ba", "ca")):
                if k not in used:
                    continue
                w(f"  input  f32_t             load_{r},     // {LATENCY['load'][k]} clocks later")
        for cls in ("out", "put"):
            if cls in has:
                w(f"  output logic             {cls}_we,")
                w(f"  output logic [4:0]       {cls}_index,")
                w(f"  output f32_t             {cls}_data,")
                w(f"  output logic [TAG-1:0]   {cls}_tag,")
        for n in names:
            w(f"  output logic             {n}_we,")
            w(f"  output logic [4:0]       {n}_index,")
            w(f"  output logic [{self.fix[1] - 1 if self.fix_watch(n) else 31}:0]      {n}_data,")
            w(f"  output logic [TAG-1:0]   {n}_tag,")
        w("  output logic             done,")
        w("  output logic [TAG-1:0]   done_tag")
        w(");")
        w(f"  localparam int II = {ii};")
        w(f"  localparam int STAGES = {stages};")
        w(f"  logic [{pb - 1}:0] phase;")
        w("  logic [5:0] now;")
        w("  logic [STAGES-1:0] valid;")
        w("  logic [TAG-1:0] tag[STAGES];")
        if uses_in:
            w("  logic [1:0] bank[STAGES];")
        w("  logic step;")
        w(f"  assign ready = phase == {pb}'(II - 1) || valid == '0;")
        w(f"  assign step = phase == {pb}'(II - 1) || (ready && start);")
        w("  always_ff @(posedge clk) begin")
        w("    now <= rst ? 6'd0 : now + 6'd1;")
        w(f"    phase <= rst || step ? {pb}'d0 : phase + {pb}'d1;")
        w("    if (rst) valid <= '0;")
        w("    else if (step) valid <= STAGES'({valid, start});")
        w("    if (step) begin")
        w("      tag[0] <= start_tag;")
        w("      for (int i = 1; i < STAGES; i++) tag[i] <= tag[i-1];")
        if uses_in:
            w("      bank[0] <= start_bank;")
            w("      for (int i = 1; i < STAGES; i++) bank[i] <= bank[i-1];")
        w("    end")
        w("  end")
        # The clock before an operand's register: phase p2 selects, p1 reads.
        w("")

        def case(signal, width, table, default="'0", indent="  "):
            """signal = table[phase]"""
            w(f"{indent}always_comb")
            w(f"{indent}  case (phase)")
            groups = {}
            for ph, v in sorted(table.items()):
                groups.setdefault(v, []).append(ph)
            for v, phs in groups.items():
                w(f"{indent}    {', '.join(f'{pb}' + chr(39) + f'd{p}' for p in phs)}: {signal} = {v};")
            w(f"{indent}    default: {signal} = {default};")
            w(f"{indent}  endcase")

        # Units
        for cls, count in self.units.items():
            for u in range(count):
                n = f"{cls}{u}"
                ports = [f"{n}_x", f"{n}_y"][:OPERANDS[cls]]
                if cls in ("out", "put"):
                    w(f"  f32_t {n}_x;")
                    continue
                if cls == "load":
                    continue
                if ports:
                    w(f"  f32_t {', '.join(ports)};")
                if cls == "fix":
                    w(f"  logic [{self.fix[1] - 1}:0] {n}_q;")
                else:
                    w(f"  f32_t {n}_q;")
                if cls in ("mul", "add"):
                    w(f"  kv_fp_{cls} {n} (.clk, .a({n}_x), .b({n}_y), .q({n}_q));")
                elif cls == "maxabs":
                    w(f"  kv_fp_maxabs {n} (.clk, .a({n}_x), .b({n}_y), .q({n}_q));")
                elif cls in ("rcp", "rsqrt"):
                    w(f"  kv_fp_{cls} {n} (.clk, .a({n}_x), .q({n}_q));")
                elif cls == "fix":
                    w(f"  kv_fp_fix #(.FRAC({self.fix[0]}), .BITS({self.fix[1]})) {n} (.clk, .a({n}_x), .q({n}_q));")
                elif cls == "i2f":
                    w(f"  logic [43:0] {n}_v;")
                    case(f"{n}_v", 44, {o.t % ii: f"ints[{o.info}]" for o in self.ops if o.cls == "i2f"}, "ints[0]")
                    w(f"  kv_fp_from_int {n} (.clk, .v({n}_v), .q({n}_q));")
        w("")

        def ring_signal(kind):
            _, cls, unit, res = kind
            return f"load_{('a', 'b', 'c', 'ba', 'ca')[res]}" if cls == "load" else f"{cls}{unit}_q"

        # Operand ports
        for (cls, unit, port), kinds in sorted(self.ports.items()):
            n = f"{cls}{unit}_{'xy'[port]}"
            ops = [o for o in self.ops if o.cls == cls and o.unit == unit]
            kinds = list(kinds)
            w(f"  // operand {n}")
            for k, kind in enumerate(kinds):
                mine = [(o, o.args[port]) for o in ops if self.kind(o.args[port]) == kind]
                r = f"{n}_r{k}"
                w(f"  f32_t {r};")
                if kind[0] == "ring":
                    table = {}
                    for o, a in mine:
                        age = o.t - 2 - (a.src[0].t + LATENCY[a.src[0].cls][a.src[1]])
                        table[(o.t - 2) % ii] = f"6'd{age}"
                    w(f"  logic [5:0] {r}_age;")
                    case(f"{r}_age", 6, table, "6'd1")
                    w(f"  kv_ring {r}_ring (.clk, .now, .d({ring_signal(kind)}), .age({r}_age), .q({r}));")
                elif kind[0] == "const":
                    w(f"  logic [6:0] {r}_at;")
                    case(f"{r}_at", 7, {(o.t - 2) % ii: f"7'd{a.src[1]}" for o, a in mine})
                    w(f"  kv_ram32 #(.LOG2(7)) {r}_ram (.clk, .we(const_we), .waddr(const_addr), .d(const_data), .raddr({r}_at), .q({r}));")
                elif kind[0] == "in":
                    w(f"  logic [5:0] {r}_at;")
                    table = {}
                    for o, a in mine:
                        word = f"4'd{a.src[1]}" if a.src[1] == a.src[2] else f"sky ? 4'd{a.src[2]} : 4'd{a.src[1]}"
                        table[(o.t - 2) % ii] = f"{{bank[{(o.t - 2) // ii}], {word}}}"
                    case(f"{r}_at", 6, table)
                    w(f"  kv_ram32 #(.LOG2(6)) {r}_ram (.clk, .we(in_we), .waddr(in_addr), .d(in_data), .raddr({r}_at), .q({r}));")
                else:
                    case(f"{r}", 32, {(o.t - 1) % ii: f"32'h{a.src[1]:08x}" for o, a in mine})
            w(f"  f32_t {n}_m;")
            case(f"{n}_m", 32, {(o.t - 1) % ii: f"{n}_r{kinds.index(self.kind(o.args[port]))}" for o in ops}, f"{n}_r0")
            expr = f"{n}_m"
            scales = {(o.t - 1) % ii: f"8'sd{a.scale}" if a.scale > 0 else f"-8'sd{-a.scale}" for o in ops for a in [o.args[port]] if a.scale}
            if scales:
                w(f"  logic signed [7:0] {n}_s;")
                case(f"{n}_s", 8, scales)
                expr = f"fp_scale2({expr}, {n}_s)"
            negs = {(o.t - 1) % ii: "1'b1" for o in ops if o.args[port].neg}
            if negs:
                w(f"  logic {n}_n;")
                case(f"{n}_n", 1, negs, "1'b0")
                expr = f"kv_flip({expr}, {n}_n)"
            w(f"  always_ff @(posedge clk) {n} <= {expr};")
            w("")

        # Results
        def event(name, entries):
            """entries: (clock, index)"""
            w("  always_comb begin")
            w(f"    {name}_we = 1'b0;")
            w(f"    {name}_index = '0;")
            w(f"    {name}_tag = tag[0];")
            w("    case (phase)")
            for t, index in entries:
                w(f"      {pb}'d{t % ii}: begin")
                w(f"        {name}_we = valid[{t // ii}];")
                w(f"        {name}_index = 5'd{index};")
                w(f"        {name}_tag = tag[{t // ii}];")
                w("      end")
            w("      default: ;")
            w("    endcase")
            w("  end")

        for cls in ("out", "put"):
            if cls in has:
                event(cls, [(o.t, o.info) for o in self.ops if o.cls == cls])
                w(f"  assign {cls}_data = fp_read({cls}0_x);")
        for n in names:
            entries = []
            sources = {}
            for name, index, (o, res) in self.watches:
                if name == n:
                    t = o.t + LATENCY[o.cls][res]
                    entries.append((t, index))
                    if (t % ii) in sources:
                        raise SystemExit(f"{self.name}: two results for {n} in one clock")
                    sources[t % ii] = f"{o.cls}{o.unit}_q"
            event(n, entries)
            case(f"{n}_data", 0, sources, "'0")
        if "load" in has:
            loads = [(o.t, o.info) for o in self.ops if o.cls == "load"]
            event("load", loads)
            L[:] = [x.replace("    load_we = ", "    load = ") for x in L]
        if uses_in:
            t = self.input_end
            w(f"  assign in_done = phase == {pb}'d{t % ii} && valid[{t // ii}];")
        t = self.length - 1
        w(f"  assign done = phase == {pb}'d{t % ii} && valid[{t // ii}];")
        w(f"  assign done_tag = tag[{t // ii}];")
        w("  function automatic f32_t kv_flip(f32_t a, logic n);")
        w("    return n ? fp_negate(a) : a;")
        w("  endfunction")
        w("endmodule")
        return "\n".join(L) + "\n"

    fix = None

    def fix_watch(self, name):
        return any(n == name and s[0].cls == "fix" for n, _, s in self.watches)


# State words, see spec/kvgpu.yaml
VIEWPORT, OFFSET_UNITS, OFFSET_SLOPE, CLIP, LIGHT, NORMAL, FOG, UV = 8, 12, 13, 16, 32, 44, 56, 60
ONE, HALF = 0x3F800000, 0x3F000000
# Words of a vertex between the programs: attributes 0..12, then
AT_U, AT_Q, AT_N, AT_R, AT_FOG, W_Z, W_IW = 0, 2, 5, 8, 12, 13, 14
CLIP_X = 0  # and y, z, w on the second output


def project(p, clip, vp):
    """Screen position from clip coordinates; vp(i): viewport words."""
    iw_raw = p.op("rcp", clip[3]).result()
    iw = iw_raw  # the unit gives |1 / w|
    x, y, z = (p.mul(clip[i], iw) for i in range(3))
    sx = p.add(vp(1), p.mul(vp(0), x))
    sy = p.add(vp(3), p.mul(vp(2), y))
    p.watch("xy", 0, p.op("fix", sx).result())
    p.watch("xy", 1, p.op("fix", sy).result())
    p.out(W_Z, p.add(z.times2(-1), literal(HALF)))
    p.out(W_IW, iw)


def vertex():
    p = Program("vertex", 16, {"mul": 4, "add": 4, "rcp": 1, "rsqrt": 1, "fix": 1, "out": 1, "put": 1},
                "Vertex: transforms, normalised normal, screen position, clip flags.")
    p.fix = (8, 20)
    # Input words: position 0..3, normal 4..6, color 7..10, texcoord 11..13, 15: one
    pos, tex = list(range(4)), [11, 12, 13, 15]
    clip = [p.dot([(const(CLIP + 4 * i + k), given(pos[k])) for k in range(4)]) for i in range(4)]
    for i in range(2):
        a = [p.mul(const(UV + 4 * i + k), given(tex[k])) for k in range(3)]
        p.out(AT_U + i, p.add(p.add(a[0], a[1]), p.add(a[2], const(UV + 4 * i + 3))))
    for i in range(3):
        p.out(AT_Q + i, p.dot([(const(LIGHT + 4 * i + k), given(pos[k], tex[k])) for k in range(4)]))
    n = [p.dot([(const(NORMAL + 3 * i + k), given(4 + k)) for k in range(3)]) for i in range(3)]
    s = p.op("rsqrt", p.dot([(v, v) for v in n])).result()
    for i in range(3):
        p.out(AT_N + i, p.mul(n[i], s))
    for i in range(4):
        p.out(AT_R + i, given(7 + i))
    p.out(AT_FOG, p.dot([(const(FOG + k), given(k)) for k in range(4)]))
    project(p, clip, lambda i: const(VIEWPORT + i))
    for i in range(4):
        p.out(i, clip[i], "put")
    # Negative distance: outside. The same order as in the clipper.
    x, y, z, w = clip
    w2 = w.times2(1)
    for k, (a, b) in enumerate([(w, z), (w, -z), (w2, x), (w2, -x), (w2, y), (w2, -y)]):
        p.watch(f"side{k}", 0, p.add(a, b))
    return p


def lerp():
    p = Program("lerp", 128, {"mul": 1, "add": 1, "rcp": 1, "fix": 1, "load": 1, "out": 1, "put": 1},
                "New corner of a clipped triangle: inner + t (outer - inner), and its screen position.")
    p.fix = (8, 20)
    # load i: a = inner, b = outer; 0..12 attributes, 16..19 clip x y z w; 20: distances
    d = p.op("load", info=20)
    t = p.mul(d.result(0), p.op("rcp", p.sub(d.result(0), d.result(1))).result())
    clip = []
    for i in list(range(16, 20)) + list(range(13)):
        v = p.op("load", info=i)
        r = p.add(v.result(0), p.mul(t, p.sub(v.result(1), v.result(0))))
        if i >= 16:
            clip.append(r)
        else:
            p.out(i, r)
    return p, clip


def setup():
    p = Program("setup", 16, {"mul": 2, "add": 1, "rcp": 1, "maxabs": 1, "i2f": 1, "fix": 1, "load": 1, "out": 1},
                "Triangle setup: depth plane and the slopes for the mip level.")
    p.fix = (40, 56)
    v = [p.op("load", info=i, at=i) for i in range(15)]
    f = [p.op("i2f", info=i).result() for i in range(11)]
    area, x10, y10, x20, y20, x21, y21, cx, cy, width, height = f
    A = p.op("rcp", area).result().times2(8)
    z0, dz1, dz2 = v[W_Z].result(0), v[W_Z].result(3), v[W_Z].result(4)
    zx = p.mul(p.sub(p.mul(dz1, y20), p.mul(dz2, y10)), A)
    zy = p.mul(p.sub(p.mul(dz2, x10), p.mul(dz1, x20)), A)
    z = p.add(p.add(z0, p.mul(zx.times2(-8), cx)), p.mul(zy.times2(-8), cy))
    slope = p.op("maxabs", zx, zy).result()
    z = p.add(z, p.add(const(OFFSET_UNITS), p.mul(const(OFFSET_SLOPE), slope)))
    for i, r in enumerate((zx, zy, z)):
        p.watch("plane", i, p.op("fix", r).result())
    # Edge 0 runs from corner 1 to 2, edge 1 from 2 to 0, edge 2 from 0 to 1.
    ex = [-y21, y20, -y10]
    ey = [x21, -x20, x10]
    iw = [v[W_IW].result(k) for k in range(3)]
    gx = [p.mul(ex[i].times2(8), iw[i]) for i in range(3)]
    gy = [p.mul(ey[i].times2(8), iw[i]) for i in range(3)]
    d = [[p.mul(v[a].result(3 + k), size) for k in range(2)] for a, size in ((0, width), (1, height))]
    k = 0
    for a in range(2):      # u, v
        for g in (gx, gy):  # x, y
            p.out(k, p.add(p.mul(g[1], d[a][0]), p.mul(g[2], d[a][1])))
            k += 1
    for g in (gx, gy):
        p.out(k, p.add(p.add(g[1], g[2]), g[0]))
        k += 1
    return p


def main():
    lp, clip = lerp()
    project(lp, clip, lambda i: const(VIEWPORT + i))
    for i in range(4):
        lp.out(i, clip[i], "put")
    stale = False
    for p in (vertex(), lp, setup()):
        p.schedule()
        text = p.emit()
        path = ROOT / "rtl" / f"kv_prog_{p.name}.sv"
        if "--check" in sys.argv:
            if not path.exists() or path.read_text() != text:
                print(f"{path.name} is out of date, run tools/gen_geom.py", file=sys.stderr)
                stale = True
        else:
            path.write_text(text)
            rings = sum(k[0] == "ring" for ks in p.ports.values() for k in ks)
            print(f"{path.name}: II {p.ii}, {p.length} clocks, {len(p.ops)} operations, {rings} ring memories, {len(text.splitlines())} lines")
    sys.exit(stale)


if __name__ == "__main__":
    main()
